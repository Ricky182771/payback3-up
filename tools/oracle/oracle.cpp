// oracle.cpp — oráculo nativo en el teléfono (M3, tarea 2): el libpayback3.so ORIGINAL
// ejecutándose en el A15, con las MISMAS APIs de Android falsas, traza y driver que el PC.
//
//   pb3_oracle SO ASSETS OUT DATA EXT OBB [segundos]
//
// Cargador: reserva el tamaño de la imagen y mapea cada PT_LOAD DESDE EL FICHERO (el código con
// PROT_EXEC: SELinux del dominio shell no deja ejecutar memoria anónima), pone a cero .bss y aplica
// RELR + RELA + JMPREL como el PC. Cada import apunta a una ranura de trampolín (tramp.S):
//   * Android/JNI/Vulkan/red/propiedades... (android::find_android_shim): "puente a Ctx", que
//     llama al mismo shim void(Ctx*) que el PC;
//   * el resto (libc, libm, liblog, libdl): "reenvío" a la bionic real, con traza;
//   * pthread_create: reenvío a w_pthread_create, que da nombre lógico al hilo (T0.1...).
// rt::call() aquí es una llamada nativa.
#include <android/log.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <media/NdkImageReader.h>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "android/android.hpp"
#include "elf_image.hpp"
#include "rt_host.hpp"
#include "trace.hpp"

struct Regs {
    uint64_t x[9];
    uint64_t pad;
    uint8_t q[8][16];
    uint64_t sp_entry, fp;
};
static_assert(sizeof(Regs) == 224 && offsetof(Regs, q) == 80 && offsetof(Regs, sp_entry) == 208, "tramp.S");

extern "C" {
extern char tramp_slots[], tramp_slots_end[];
void fwd_call(void* fn, Regs* r, uint64_t stack_src, uint64_t nbytes);
void tramp_dispatch(Regs* r, uint32_t slot);
}

namespace rt {

uint64_t g_base = 0;
bool g_oracle_layout = false;

namespace {

constexpr uint64_t kSlotSize = 8;
struct Slot { std::string name; Shim shim; void* fn; };
std::vector<Slot> g_slots;
std::unordered_map<std::string, uint32_t> g_slot_by_name;
std::recursive_mutex g_slot_mu;
elfimg::Image* g_img = nullptr;
uint64_t g_span = 0;

uint64_t slot_addr(uint32_t i) { return reinterpret_cast<uint64_t>(tramp_slots) + kSlotSize * i; }
uint32_t n_slots() { return (uint32_t)((tramp_slots_end - tramp_slots) / kSlotSize); }

uint64_t new_slot(const std::string& name, Shim s, void* fn) {
    std::lock_guard<std::recursive_mutex> l(g_slot_mu);
    auto it = g_slot_by_name.find(name);
    if (it != g_slot_by_name.end()) {
        if (s) g_slots[it->second].shim = s, g_slots[it->second].fn = nullptr;
        return slot_addr(it->second);
    }
    if (g_slots.size() >= n_slots()) { std::fprintf(stderr, "oráculo: sin ranuras de trampolín\n"); std::abort(); }
    g_slots.push_back({name, s, fn});
    g_slot_by_name[name] = (uint32_t)g_slots.size() - 1;
    return slot_addr((uint32_t)g_slots.size() - 1);
}

uint64_t tpidr() { uint64_t v; asm volatile("mrs %0, tpidr_el0" : "=r"(v)); return v; }

void regs_to_ctx(const Regs* r, Ctx* c, uint32_t slot) {
    std::memset(c, 0, sizeof *c);
    for (int i = 0; i < 9; i++) c->x[i] = r->x[i];
    for (int i = 0; i < 8; i++) std::memcpy(&c->vr[i], r->q[i], 16);
    c->sp = r->sp_entry;
    c->x[29] = ld<uint64_t>(r->fp);       // x29 del llamador
    c->x[30] = ld<uint64_t>(r->fp + 8);   // dirección de retorno
    c->pc = slot_addr(slot);
    c->tpidr_el0 = tpidr();
    c->stack_lo = r->sp_entry - (8 << 20);
    c->stack_hi = r->sp_entry + (8 << 20);
}

// Import sin nada que lo implemente (ni falso ni en la bionic del proceso).
void missing(Ctx* c) {
    const std::string* n = handle_name(c->pc);
    std::fprintf(stderr, "oráculo: import sin resolver: %s\nbacktrace:\n%s", n ? n->c_str() : "?", guest_backtrace(c).c_str());
    trace_note("FATAL import sin resolver: " + (n ? *n : std::string("?")));
    trace_flush_all("missing_import");
    std::_Exit(134);
}

// ---------------------------------------------------------------- pthread_create con nombre lógico
struct TStart { void* (*fn)(void*); void* arg; std::string name; };
void* tstart(void* p) {
    TStart s = *static_cast<TStart*>(p);
    delete static_cast<TStart*>(p);
    pthread_attr_t a;
    void* lo = nullptr;
    size_t sz = 0;
    if (pthread_getattr_np(pthread_self(), &a) == 0) { pthread_attr_getstack(&a, &lo, &sz); pthread_attr_destroy(&a); }
    trace_set_thread(s.name, reinterpret_cast<uint64_t>(lo), reinterpret_cast<uint64_t>(lo) + sz);
    return s.fn(s.arg);
}
int w_pthread_create(pthread_t* t, const pthread_attr_t* a, void* (*fn)(void*), void* arg) {
    auto* s = new TStart{fn, arg, trace_child()};
    int e = pthread_create(t, a, tstart, s);
    if (e) delete s;
    return e;
}

uint64_t import_fn(const std::string& name) {
    if (Shim s = android::find_android_shim(name)) return new_slot(name, s, nullptr);
    void* fn = name == "pthread_create" ? reinterpret_cast<void*>(w_pthread_create) : dlsym(RTLD_DEFAULT, name.c_str());
    if (!fn) {
        std::fprintf(stderr, "oráculo: aviso: %s no está en la bionic del proceso\n", name.c_str());
        return new_slot(name, missing, nullptr);
    }
    return new_slot(name, nullptr, fn);
}

// SL_IID_*: como en el PC, variables propias (el OpenSL falso compara el puntero).
uint8_t g_sl_iid_data[4][16] = {{1}, {2}, {3}, {4}};
uint64_t g_sl_iid[4] = {reinterpret_cast<uint64_t>(g_sl_iid_data[0]), reinterpret_cast<uint64_t>(g_sl_iid_data[1]),
                        reinterpret_cast<uint64_t>(g_sl_iid_data[2]), reinterpret_cast<uint64_t>(g_sl_iid_data[3])};

uint64_t page_down(uint64_t v) { return v & ~0xFFFull; }
uint64_t page_up(uint64_t v) { return (v + 0xFFF) & ~0xFFFull; }

}  // namespace

// ---------------------------------------------------------------- API del runtime (lado teléfono)
Ctx* thread_ctx() {
    thread_local Ctx* c = nullptr;
    if (!c) {
        c = static_cast<Ctx*>(std::calloc(1, sizeof(Ctx)));
        c->tpidr_el0 = tpidr();
    }
    return c;
}

uint64_t call_addr(Ctx* c, uint64_t addr) {
    Regs r{};
    for (int i = 0; i < 9; i++) r.x[i] = c->x[i];
    for (int i = 0; i < 8; i++) std::memcpy(r.q[i], &c->vr[i], 16);
    fwd_call(reinterpret_cast<void*>(addr), &r, 0, 0);
    c->x[0] = r.x[0], c->x[1] = r.x[1];
    std::memcpy(&c->vr[0], r.q[0], 16);
    std::memcpy(&c->vr[1], r.q[1], 16);
    return c->x[0];
}

uint64_t register_handle(const std::string& name, Shim s) { return new_slot(name, s, nullptr); }
const std::string* handle_name(uint64_t addr) {
    uint64_t lo = reinterpret_cast<uint64_t>(tramp_slots);
    if (addr < lo || addr >= lo + kSlotSize * g_slots.size() || (addr - lo) % kSlotSize) return nullptr;
    return &g_slots[(addr - lo) / kSlotSize].name;
}
uint64_t export_addr(const std::string& name) {
    for (auto& s : g_img->dynsyms) if (s.defined() && s.name == name) return s.value;
    return 0;
}
uint64_t image_span() { return g_span; }

void* find_data_import(const std::string& name) {
    static const char* const kSl[] = {"SL_IID_ENGINE", "SL_IID_ANDROIDSIMPLEBUFFERQUEUE", "SL_IID_ANDROIDCONFIGURATION", "SL_IID_PLAY"};
    for (int i = 0; i < 4; i++) if (name == kSl[i]) return &g_sl_iid[i];
    return dlsym(RTLD_DEFAULT, name.c_str());
}

std::string guest_symbol(uint64_t a) {
    char b[64];
    if (a >= g_base && a < g_base + g_span) std::snprintf(b, sizeof b, "img+0x%llx", (unsigned long long)(a - g_base));
    else std::snprintf(b, sizeof b, "0x%llx (fuera del .so)", (unsigned long long)a);
    return b;
}
std::string guest_backtrace(const Ctx* c) {
    std::string s = "  #0 " + guest_symbol(c->x[30]) + "\n";
    uint64_t fp = c->x[29];
    for (int i = 1; i < 64 && fp && !(fp & 15) && fp >= c->stack_lo && fp + 16 <= c->stack_hi; i++) {
        uint64_t lr = ld<uint64_t>(fp + 8), next = ld<uint64_t>(fp);
        if (!lr) break;
        s += "  #" + std::to_string(i) + " " + guest_symbol(lr) + "\n";
        if (next <= fp) break;
        fp = next;
    }
    return s;
}

// Carga y relocaliza el .so desde el fichero.
void load_native(const std::string& so) {
    g_img = new elfimg::Image(so);
    g_span = page_up(g_img->memory_span());
    int fd = open(so.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) { std::perror("oráculo: open"); std::exit(1); }
    void* res = mmap(nullptr, g_span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (res == MAP_FAILED) { std::perror("oráculo: reserva"); std::exit(1); }
    uint64_t base = reinterpret_cast<uint64_t>(res);
    for (auto& ph : g_img->phdrs) {
        if (ph.p_type != PT_LOAD) continue;
        // Durante la relocalización todo lo que se escribe es RW; el código, R+X y nunca W.
        int prot = (ph.p_flags & PF_X) ? PROT_READ | PROT_EXEC : PROT_READ | PROT_WRITE;
        uint64_t start = page_down(ph.p_vaddr), fend = ph.p_vaddr + ph.p_filesz, mend = ph.p_vaddr + ph.p_memsz;
        void* m = mmap(reinterpret_cast<void*>(base + start), page_up(fend) - start, prot, MAP_PRIVATE | MAP_FIXED, fd,
                       (off_t)page_down(ph.p_offset));
        if (m == MAP_FAILED) { std::perror("oráculo: mmap PT_LOAD"); std::exit(1); }
        if (ph.p_memsz > ph.p_filesz) {   // .bss: resto de la última página a cero, y páginas anónimas
            if (prot & PROT_WRITE) std::memset(reinterpret_cast<void*>(base + fend), 0, page_up(fend) - fend);
            if (page_up(mend) > page_up(fend) &&
                mmap(reinterpret_cast<void*>(base + page_up(fend)), page_up(mend) - page_up(fend), prot,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) {
                std::perror("oráculo: mmap bss");
                std::exit(1);
            }
        }
    }
    close(fd);
    g_base = base;
    int missing_data = 0;
    for (auto& r : g_img->relocs) {
        uint64_t* where = reinterpret_cast<uint64_t*>(base + r.offset);
        switch (r.type) {
        case R_AARCH64_RELATIVE: *where = base + (uint64_t)r.addend; break;
        case R_AARCH64_ABS64:
        case R_AARCH64_GLOB_DAT:
        case R_AARCH64_JUMP_SLOT: {
            const elfimg::Symbol& s = g_img->dynsyms.at(r.sym);
            uint64_t v;
            if (s.defined()) v = base + s.value;
            else if (s.type == STT_OBJECT) {
                void* d = find_data_import(s.name);
                if (!d) { std::fprintf(stderr, "oráculo: dato importado sin resolver: %s\n", s.name.c_str()); missing_data++; }
                v = reinterpret_cast<uint64_t>(d);
            } else v = import_fn(s.name);
            *where = v + (r.type == R_AARCH64_JUMP_SLOT ? 0 : (uint64_t)r.addend);
            break;
        }
        default: std::fprintf(stderr, "oráculo: relocación no soportada %u\n", r.type); std::exit(1);
        }
    }
    std::fprintf(stderr, "oráculo: imagen en %p (%llu MB), %zu ranuras de trampolín, %d datos sin resolver\n", res,
                 (unsigned long long)(g_span >> 20), g_slots.size(), missing_data);
}

}  // namespace rt

using namespace rt;

extern "C" void tramp_dispatch(Regs* r, uint32_t slot) {
    Slot& s = g_slots[slot];   // las ranuras no se mueven: g_slots se reserva entero al inicio
    Ctx c;
    regs_to_ctx(r, &c, slot);
    if (s.shim) {
        {
            TraceScope ts(&c, s.name.c_str());
            s.shim(&c);
        }
        r->x[0] = c.x[0], r->x[1] = c.x[1];
        std::memcpy(r->q[0], &c.vr[0], 16);
        std::memcpy(r->q[1], &c.vr[1], 16);
        return;
    }
    void* scope = trace_pre(&c, s.name.c_str());
    fwd_call(s.fn, r, r->sp_entry, 256);
    c.x[0] = r->x[0], c.x[1] = r->x[1];
    std::memcpy(&c.vr[0], r->q[0], 16);
    trace_post(scope, &c);
}

// M4 tarea 3: superficie para el Vulkan REAL del teléfono. El juego la crea antes que el dispositivo
// y este proceso no tiene ventana, así que se usa el ANativeWindow de un AImageReader de 1280x720:
// una cola de buffers de verdad, sin nada en pantalla.
uint64_t oracle_surface(uint64_t instance) {
    AImageReader* r = nullptr;
    ANativeWindow* w = nullptr;
    if (AImageReader_new(1280, 720, AIMAGE_FORMAT_RGBA_8888, 4, &r) != AMEDIA_OK || AImageReader_getWindow(r, &w) != AMEDIA_OK) return 0;
    auto f = reinterpret_cast<int (*)(uint64_t, const void*, const void*, uint64_t*)>(android::vk_real_proc(instance, "vkCreateAndroidSurfaceKHR"));
    struct { int type; const void* next; uint32_t flags; ANativeWindow* window; } ci{1000008000 /* ANDROID_SURFACE_CREATE_INFO_KHR */, nullptr, 0, w};
    uint64_t s = 0;
    return f && f(instance, &ci, nullptr, &s) == 0 ? s : 0;
}

int main(int argc, char** argv) {
    if (argc < 7) {
        std::fprintf(stderr, "uso: %s SO ASSETS OUT DATA EXT OBB [segundos]\n", argv[0]);
        return 1;
    }
    g_slots.reserve(n_slots());
    android::Paths p;
    p.assets = argv[2];
    p.internal_data = argv[4];
    p.external_data = argv[5];
    p.obb = argv[6];
    android::set_paths(p);
    // liblog abre su socket a logd en el primer mensaje: que sea ahora, antes de reservar los fds
    // bajos (en el PC no hay ese fd y si no, los del juego saldrían desplazados).
    __android_log_write(3 /* DEBUG */, "pb3_oracle", "inicio");
    android::reserve_low_fds();
    std::string out = argv[3];
    int timeout = argc > 7 ? std::atoi(argv[7]) : 120;
    setenv("TZ", "UTC", 1);
    tzset();
    if (!std::getenv("PB3_NOTRACE")) {
        trace_start(out);
        trace_path_alias(p.internal_data, "$DATA");
        trace_path_alias(p.external_data, "$EXT");
        trace_path_alias(p.obb, "$OBB");
        trace_path_alias(p.assets, "$ASSETS");
        g_trace_handle_name = handle_name;
    }
    static android::VkPlatform plat;
    plat.create_surface = oracle_surface;
    android::set_vk_platform(&plat);
    android::vk_load();   // nada si PB3_VK_HOST (modo M3: vkEnumerateInstance* falsos)
    load_native(argv[1]);
    trace_image(g_base, g_span);
    {
        pthread_attr_t a;
        void* lo = nullptr;
        size_t sz = 0;
        if (pthread_getattr_np(pthread_self(), &a) == 0) { pthread_attr_getstack(&a, &lo, &sz); pthread_attr_destroy(&a); }
        trace_set_thread("T0", reinterpret_cast<uint64_t>(lo), reinterpret_cast<uint64_t>(lo) + sz);
    }
    Ctx* c = thread_ctx();
    uint64_t arr = g_img->dyn(DT_INIT_ARRAY), n = g_img->dyn(DT_INIT_ARRAYSZ) / 8;
    trace_note("carga: DT_INIT_ARRAY (" + std::to_string(n) + ")");
    for (uint64_t i = 0; i < n; i++) call(c, ld<uint64_t>(g_base + arr + 8 * i));
    trace_note("carga: JNI_OnLoad");
    uint64_t r = call(c, g_base + export_addr("JNI_OnLoad"), jni_vm(), 0);
    trace_note("carga: JNI_OnLoad = " + std::to_string((uint32_t)r));
    return android::run_lifecycle(out, timeout);
}
