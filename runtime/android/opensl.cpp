// opensl.cpp — OpenSL ES falso: sumidero nulo (M3, tarea 4). Compartido PC/teléfono.
//
// "No disponible" no sirve: HW_InitAudio hace assert(result == SL_RESULT_SUCCESS) desde
// slCreateEngine. Así que se implementa lo que usa el juego (y nada más):
//   engine:  Realize, GetInterface(SL_IID_ENGINE) -> CreateOutputMix, CreateAudioPlayer
//   player (fuente: cola de buffers Android + PCM): GetInterface(ANDROIDCONFIGURATION, PLAY,
//            ANDROIDSIMPLEBUFFERQUEUE), SetConfiguration, Realize, SetPlayState, Enqueue,
//            RegisterCallback, GetState, Clear
// El audio no va a ningún sitio: un hilo "reloj" consume cada buffer encolado al ritmo de su
// formato PCM (48 kHz estéreo 16 bits -> 0x800 bytes = 10,67 ms) y llama a la función de la cola
// (código del juego) como lo haría el hilo de AudioTrack. En la traza es el hilo "SLbq".
// Con una plataforma (M5, set_audio_platform: SDL en el PC) no hay hilo reloj: el anfitrión pide cada
// buffer con audio_pop() cuando lo va a consumir, y ahí se llama a la función de la cola.
// Las vtables son handles (PC) / trampolines (teléfono); cualquier método no implementado
// devuelve SL_RESULT_FEATURE_UNSUPPORTED y queda registrado.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "android.hpp"

namespace rt {
void* find_data_import(const std::string& name);   // SL_IID_*: la variable importada (PC: shims.cpp)
}

namespace rt::android {

namespace {

constexpr uint32_t kOk = 0, kUnsupported = 0x0C, kParam = 0x02, kBufferInsufficient = 0x07;

// Un objeto OpenSL con todas sus interfaces: el puntero de interfaz que ve el juego es la
// dirección de uno de estos campos, que contiene la dirección de la vtable.
struct Obj {
    uint64_t obj_vt = 0, eng_vt = 0, play_vt = 0, bq_vt = 0, cfg_vt = 0;
    std::string name;
    bool is_engine = false, is_player = false;
    // reproductor
    uint32_t channels = 2, rate_mhz = 48000000, bits = 16;
    uint32_t play_state = 1;   // SL_PLAYSTATE_STOPPED
    std::deque<std::pair<uint64_t, uint32_t>> queue;
    uint64_t cb = 0, cb_ctx = 0, played = 0;
    std::mutex mu;
    std::condition_variable cv;
    std::thread clock;
};

// Interfaz -> objeto: Field es el índice del campo *_vt al que apunta la interfaz.
template <int Field> Obj* from(Ctx* c) { return reinterpret_cast<Obj*>(c->x[0] - 8 * Field); }

int g_objn = 0;
const AudioPlatform* g_plat = nullptr;
std::atomic<Obj*> g_player{nullptr};   // el juego crea uno solo
std::mutex g_mu;

// Variable importada SL_IID_X: su valor es el SLInterfaceID que pasa el juego.
bool is_iid(uint64_t iid, const char* name) {
    void* var = find_data_import(name);
    return var && iid == *static_cast<uint64_t*>(var);
}

uint64_t vtable(const char* itf, const std::vector<std::pair<std::string, Shim>>& methods, int n);
void unsupported(Ctx* c) {
    const std::string* n = handle_name(c->pc);
    log("OpenSL: método no implementado " + (n ? *n : std::string("?")));
    ret(c, kUnsupported);
}

Obj* new_obj(const std::string& kind);

// ---------------------------------------------------------------- SLObjectItf
void obj_Realize(Ctx* c) { ret(c, kOk); }
void obj_Resume(Ctx* c) { ret(c, kOk); }
void obj_GetState(Ctx* c) { st<uint32_t>(X(c, 1), 4 /* SL_OBJECT_STATE_REALIZED */); ret(c, kOk); }
void obj_GetInterface(Ctx* c) {   // (self, iid, void* pInterface)
    Obj* o = from<0>(c);
    uint64_t iid = X(c, 1), out = 0;
    if (o->is_engine && is_iid(iid, "SL_IID_ENGINE")) out = reinterpret_cast<uint64_t>(&o->eng_vt);
    else if (o->is_player && is_iid(iid, "SL_IID_PLAY")) out = reinterpret_cast<uint64_t>(&o->play_vt);
    else if (o->is_player && is_iid(iid, "SL_IID_ANDROIDSIMPLEBUFFERQUEUE")) out = reinterpret_cast<uint64_t>(&o->bq_vt);
    else if (o->is_player && is_iid(iid, "SL_IID_ANDROIDCONFIGURATION")) out = reinterpret_cast<uint64_t>(&o->cfg_vt);
    if (!out) { log("OpenSL: GetInterface de una interfaz no soportada en " + o->name); ret(c, kUnsupported); return; }
    st<uint64_t>(X(c, 2), out);
    ret(c, kOk);
}
void obj_Destroy(Ctx* c) {
    Obj* o = from<0>(c);
    {
        std::lock_guard<std::mutex> l(o->mu);
        o->play_state = 0;   // el hilo reloj termina
    }
    o->cv.notify_all();
    if (o->clock.joinable()) o->clock.join();
    if (o == g_player) {
        g_plat->start((int)o->channels, (int)(o->rate_mhz / 1000), false);
        g_player = nullptr;
    }
    ret(c, 0);   // shortcut: el objeto no se libera (la traza conserva su nombre)
}

// ---------------------------------------------------------------- SLEngineItf
// CreateOutputMix(self, SLObjectItf* pMix, numInterfaces, ids, required)
void eng_CreateOutputMix(Ctx* c) {
    Obj* o = new_obj("OutputMix");
    st<uint64_t>(X(c, 1), reinterpret_cast<uint64_t>(&o->obj_vt));
    ret(c, kOk);
}
// CreateAudioPlayer(self, SLObjectItf* pPlayer, SLDataSource* src, SLDataSink* snk, n, ids, req)
// SLDataSource = {void* pLocator, void* pFormat}; locator {u32 0x800007BD, u32 numBuffers};
// SLDataFormat_PCM = {u32 formatType=2, numChannels, samplesPerSec (mHz), bitsPerSample, ...}
void eng_CreateAudioPlayer(Ctx* c) {
    uint64_t src = X(c, 2);
    uint64_t loc = ld<uint64_t>(src), fmt = ld<uint64_t>(src + 8);
    if (ld<uint32_t>(loc) != 0x800007BD || ld<uint32_t>(fmt) != 2) {
        log("OpenSL: CreateAudioPlayer con una fuente que no es cola de buffers + PCM");
        ret(c, kUnsupported);
        return;
    }
    Obj* o = new_obj("AudioPlayer");
    o->is_player = true;
    o->channels = ld<uint32_t>(fmt + 4);
    o->rate_mhz = ld<uint32_t>(fmt + 8);
    o->bits = ld<uint32_t>(fmt + 12);
    log("OpenSL: reproductor PCM " + std::to_string(o->channels) + " canales, " + std::to_string(o->rate_mhz / 1000) + " Hz, " +
        std::to_string(o->bits) + " bits, " + std::to_string(ld<uint32_t>(loc + 4)) + " buffers (sumidero nulo)");
    st<uint64_t>(X(c, 1), reinterpret_cast<uint64_t>(&o->obj_vt));
    ret(c, kOk);
}

// ---------------------------------------------------------------- SLAndroidConfigurationItf
void cfg_SetConfiguration(Ctx* c) { ret(c, kOk); }   // (self, key, pValue, size): "androidPerformanceMode"...

// ---------------------------------------------------------------- reloj de la cola
void clock_main(Obj* o) {
    Ctx* c = thread_ctx();   // hilo nuevo, sin marco del invitado: correcto aquí
    trace_set_thread("SLbq", c->stack_lo, c->stack_hi);
    auto next = std::chrono::steady_clock::now();
    for (;;) {
        std::pair<uint64_t, uint32_t> buf;
        {
            std::unique_lock<std::mutex> l(o->mu);
            o->cv.wait(l, [&] { return o->play_state == 0 || (o->play_state == 3 && !o->queue.empty()); });
            if (o->play_state == 0) return;
            buf = o->queue.front();
        }
        uint64_t frame_bytes = std::max<uint64_t>(1, o->channels * (o->bits / 8));
        double secs = (double)(buf.second / frame_bytes) * 1000.0 / o->rate_mhz;
        auto now = std::chrono::steady_clock::now();
        if (next < now) next = now;   // si el juego tardó en encolar, no se "recupera" tiempo
        next += std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(secs));
        std::this_thread::sleep_until(next);
        uint64_t cb, ctx;
        {
            std::lock_guard<std::mutex> l(o->mu);
            if (o->queue.empty()) continue;   // Clear() mientras tanto
            o->queue.pop_front();
            o->played++;
            cb = o->cb, ctx = o->cb_ctx;
        }
        // void callback(SLAndroidSimpleBufferQueueItf caller, void* context)
        if (cb) call(c, cb, reinterpret_cast<uint64_t>(&o->bq_vt), ctx);
    }
}

// ---------------------------------------------------------------- SLPlayItf
void play_SetPlayState(Ctx* c) {
    Obj* o = from<2>(c);
    uint32_t s = (uint32_t)X(c, 1);
    if (s < 1 || s > 3) { ret(c, kParam); return; }
    {
        std::lock_guard<std::mutex> l(o->mu);
        o->play_state = s;
        if (!g_plat && !o->clock.joinable()) o->clock = std::thread(clock_main, o);
    }
    if (g_plat) {
        g_player = o;
        g_plat->start((int)o->channels, (int)(o->rate_mhz / 1000), s == 3);
    }
    o->cv.notify_all();
    ret(c, kOk);
}
void play_GetPlayState(Ctx* c) { Obj* o = from<2>(c); st<uint32_t>(X(c, 1), o->play_state); ret(c, kOk); }

// ---------------------------------------------------------------- SLAndroidSimpleBufferQueueItf
void bq_Enqueue(Ctx* c) {   // (self, const void* buf, SLuint32 size)
    Obj* o = from<3>(c);
    {
        std::lock_guard<std::mutex> l(o->mu);
        if (o->queue.size() >= 8) { ret(c, kBufferInsufficient); return; }
        o->queue.push_back({X(c, 1), (uint32_t)X(c, 2)});
        if (g_plat && g_plat->enqueued) g_plat->enqueued(P<void>(c, 1), (uint32_t)X(c, 2));
    }
    o->cv.notify_all();
    ret(c, kOk);
}
void bq_Clear(Ctx* c) {
    Obj* o = from<3>(c);
    std::lock_guard<std::mutex> l(o->mu);
    o->queue.clear();
    ret(c, kOk);
}
void bq_GetState(Ctx* c) {   // SLAndroidSimpleBufferQueueState {u32 count, u32 index}
    Obj* o = from<3>(c);
    std::lock_guard<std::mutex> l(o->mu);
    st<uint32_t>(X(c, 1), (uint32_t)o->queue.size());
    st<uint32_t>(X(c, 1) + 4, (uint32_t)o->played);
    ret(c, kOk);
}
void bq_RegisterCallback(Ctx* c) {   // (self, callback, context)
    Obj* o = from<3>(c);
    std::lock_guard<std::mutex> l(o->mu);
    o->cb = X(c, 1), o->cb_ctx = X(c, 2);
    ret(c, kOk);
}

// Vtable de n entradas; las no listadas, "no soportado".
uint64_t vtable(const char* itf, const std::vector<std::pair<std::string, Shim>>& methods, int n) {
    auto* vt = new uint64_t[n];
    for (int i = 0; i < n; i++) vt[i] = register_handle(std::string(itf) + "::#" + std::to_string(i), unsupported);
    for (size_t i = 0; i < methods.size(); i++)
        if (methods[i].second) vt[i] = register_handle(std::string(itf) + "::" + methods[i].first, methods[i].second);
    trace_object(reinterpret_cast<uint64_t>(vt), 8 * n, std::string("vtbl:") + itf);
    return reinterpret_cast<uint64_t>(vt);
}

struct Vtables { uint64_t obj, eng, play, bq, cfg; };
const Vtables& vts() {
    static const Vtables v = {
        vtable("SLObjectItf", {{"Realize", obj_Realize}, {"Resume", obj_Resume}, {"GetState", obj_GetState},
                               {"GetInterface", obj_GetInterface}, {"RegisterCallback", nullptr}, {"AbortAsyncOperation", nullptr},
                               {"Destroy", obj_Destroy}}, 10),
        vtable("SLEngineItf", {{"CreateLEDDevice", nullptr}, {"CreateVibraDevice", nullptr}, {"CreateAudioPlayer", eng_CreateAudioPlayer},
                               {"CreateAudioRecorder", nullptr}, {"CreateMidiPlayer", nullptr}, {"CreateListener", nullptr},
                               {"Create3DGroup", nullptr}, {"CreateOutputMix", eng_CreateOutputMix}}, 15),
        vtable("SLPlayItf", {{"SetPlayState", play_SetPlayState}, {"GetPlayState", play_GetPlayState}}, 12),
        vtable("SLAndroidSimpleBufferQueueItf", {{"Enqueue", bq_Enqueue}, {"Clear", bq_Clear}, {"GetState", bq_GetState},
                                                 {"RegisterCallback", bq_RegisterCallback}}, 4),
        vtable("SLAndroidConfigurationItf", {{"SetConfiguration", cfg_SetConfiguration}}, 4),
    };
    return v;
}

Obj* new_obj(const std::string& kind) {
    const Vtables& v = vts();
    std::lock_guard<std::mutex> l(g_mu);
    Obj* o = new Obj;
    o->obj_vt = v.obj, o->eng_vt = v.eng, o->play_vt = v.play, o->bq_vt = v.bq, o->cfg_vt = v.cfg;
    o->name = "SL" + kind + "#" + std::to_string(g_objn++);
    trace_object(reinterpret_cast<uint64_t>(o), 5 * 8, o->name);
    return o;
}

// SLresult slCreateEngine(SLObjectItf* pEngine, numOptions, options, numInterfaces, ids, required)
void sh_slCreateEngine(Ctx* c) {
    Obj* o = new_obj("Engine");
    o->is_engine = true;
    st<uint64_t>(X(c, 0), reinterpret_cast<uint64_t>(&o->obj_vt));
    ret(c, kOk);
}

}  // namespace

void set_audio_platform(const AudioPlatform* p) { g_plat = p; }
bool audio_pop(void (*put)(const void* pcm, uint32_t bytes)) {
    Obj* o = g_player;
    if (!o) return false;
    uint64_t cb, ctx;
    {
        std::lock_guard<std::mutex> l(o->mu);
        if (o->play_state != 3 || o->queue.empty()) return false;
        put(reinterpret_cast<const void*>(o->queue.front().first), o->queue.front().second);
        o->queue.pop_front();
        o->played++;
        cb = o->cb, ctx = o->cb_ctx;
    }
    // Hilo de audio de SDL: no hay marco del invitado, así que thread_ctx() es correcto aquí.
    if (cb) call(thread_ctx(), cb, reinterpret_cast<uint64_t>(&o->bq_vt), ctx);
    return true;
}

Shim find_opensl_shim(const std::string& n) { return n == "slCreateEngine" ? sh_slCreateEngine : nullptr; }

}  // namespace rt::android
