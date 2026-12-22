// audio.cpp — la cola OpenSL del juego sonando con SDL3 (M5, tarea 2).
//
// El juego encola bloques PCM s16 estéreo a 48 kHz de 0x800 bytes (512 frames, 10,67 ms) y tiene 3 en
// vuelo. SDL pide datos desde su hilo de audio: se le da el siguiente bloque y en ese momento se llama a la
// función de la cola, que despierta al mezclador del juego. Latencia: los 3 bloques del juego (32 ms)
// más un periodo del dispositivo (se piden 512 frames).
//
// PB3_AUDIO_REC=1 graba los dos lados: OUT/audio_juego.s16 (lo que el juego encola) y OUT/audio_sdl.s16
// (lo que sale de la mezcla de SDL hacia el dispositivo, tras la conversión de formato). Los huecos que
// rellena este código van en OUT/audio_huecos.tsv (posición en frames, duración).
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <mutex>
#include <vector>

#include "android/android.hpp"
#include "host.hpp"

namespace host {
namespace {

SDL_AudioStream* g_stream = nullptr;
FILE *g_rec_game = nullptr, *g_rec_sdl = nullptr, *g_gaps = nullptr;
int g_frame_bytes = 4;
std::atomic<uint64_t> g_given{0}, g_underruns{0}, g_silence{0};
std::atomic<bool> g_playing{false}, g_suspended{false};
std::string g_info = "sin abrir";
std::mutex g_mu;   // start (hilo del juego) y suspend (principal)

void put(const void* pcm, uint32_t bytes) {
    SDL_PutAudioStreamData(g_stream, pcm, (int)bytes);
    g_given += bytes;
}

// Cortes que la cola del juego no ve: el hilo de SDL llega tarde (el dispositivo ya se quedó sin datos) o la
// función del juego tarda más que un periodo. Con hora, para cruzarlos con lo que se oyó.
std::atomic<uint64_t> g_late{0}, g_late_max{0}, g_slow{0}, g_slow_max{0};
std::atomic<Uint64> g_last_feed{0};
struct FeedClock {
    Uint64 t0 = SDL_GetTicksNS();
    explicit FeedClock(int need) {
        Uint64 last = g_last_feed.exchange(t0), gap = last ? t0 - last : 0;
        Uint64 period = (Uint64)(need / g_frame_bytes) * 1000000000 / 48000;
        if (gap > g_late_max) g_late_max = gap;
        if (gap > 2 * period + 2000000) g_late++, report("el hilo de audio llegó tarde", gap);
    }
    ~FeedClock() {
        Uint64 d = SDL_GetTicksNS() - t0;
        if (d > g_slow_max) g_slow_max = d;
        if (d > 8000000) g_slow++, report("el mezclador del juego tardó", d);
    }
    void report(const char* what, Uint64 ns) { std::fprintf(stderr, "[audio] %.2f s: %s (%.1f ms)\n", (double)t0 / 1e9, what, (double)ns / 1e6); }
};

void SDLCALL feed(void*, SDL_AudioStream*, int need, int) {
    if (need <= 0) return;
    FeedClock clock(need);
    uint32_t before = (uint32_t)g_given.load();
    while ((int)((uint32_t)g_given.load() - before) < need) {
        if (rt::android::audio_pop(put)) continue;
        // Cola vacía: silencio. Es un underrun solo si ya había sonado algo (al arrancar no hay nada que dar).
        int gap = need - (int)((uint32_t)g_given.load() - before);
        if (g_given && g_playing) {
            g_underruns++;
            g_silence += (uint64_t)gap;
        }
        if (g_gaps) std::fprintf(g_gaps, "%llu\t%d\n", (unsigned long long)(g_given / g_frame_bytes), gap / g_frame_bytes);
        std::vector<uint8_t> zero((size_t)gap, 0);
        put(zero.data(), (uint32_t)gap);
        break;
    }
}

void SDLCALL postmix(void*, const SDL_AudioSpec* spec, float* buf, int bytes) {
    static std::vector<int16_t> s;
    size_t n = (size_t)bytes / sizeof(float);
    s.resize(n);
    for (size_t i = 0; i < n; i++) s[i] = (int16_t)std::lrintf(std::fmin(std::fmax(buf[i] * 32768.0f, -32768.0f), 32767.0f));
    if (spec->freq == 48000 && spec->channels == 2) std::fwrite(s.data(), 2, n, g_rec_sdl);
}

void apply() {   // con g_mu
    if (!g_stream) return;
    g_last_feed = 0;
    if (g_playing && !g_suspended) SDL_ResumeAudioStreamDevice(g_stream);
    else SDL_PauseAudioStreamDevice(g_stream);
}

void start(int channels, int hz, bool playing) {
    std::lock_guard<std::mutex> l(g_mu);
    g_playing = playing;
    if (!g_stream && playing) {
        SDL_AudioSpec spec{SDL_AUDIO_S16LE, channels, hz};
        g_frame_bytes = 2 * channels;
        g_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, nullptr);
        if (!g_stream) {
            g_info = std::string("SDL_OpenAudioDeviceStream: ") + SDL_GetError();
            std::fprintf(stderr, "[audio] %s\n", g_info.c_str());
            return;
        }
        SDL_AudioDeviceID dev = SDL_GetAudioStreamDevice(g_stream);
        SDL_AudioSpec got{};
        int frames = 0;
        SDL_GetAudioDeviceFormat(dev, &got, &frames);
        char b[256];
        std::snprintf(b, sizeof b, "SDL %s: el juego da s16 %d canales %d Hz; dispositivo %s %d canales %d Hz, %d frames por periodo (%.1f ms); latencia ~%.1f ms",
                      SDL_GetCurrentAudioDriver(), channels, hz, SDL_GetAudioFormatName(got.format), got.channels, got.freq, frames,
                      1000.0 * frames / got.freq, 3 * 512000.0 / hz + 1000.0 * frames / got.freq);
        g_info = b;
        std::fprintf(stderr, "[audio] %s\n", b);
        if (g_rec_sdl) SDL_SetAudioPostmixCallback(dev, postmix, nullptr);
    }
    apply();
}

void enqueued(const void* pcm, uint32_t bytes) { std::fwrite(pcm, 1, bytes, g_rec_game); }

}  // namespace

void audio_init(const std::string& out) {
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_NAME, "Payback 3 UP");
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {   // sin audio se juega igual: el reloj de opensl.cpp
        std::fprintf(stderr, "[audio] sin audio: %s\n", SDL_GetError());
        return;
    }
    static rt::android::AudioPlatform p;
    p.start = start;
    const char* rec = std::getenv("PB3_AUDIO_REC");
    if (rec && *rec == '1') {
        g_rec_game = std::fopen((out + "/audio_juego.s16").c_str(), "wb");
        g_rec_sdl = std::fopen((out + "/audio_sdl.s16").c_str(), "wb");
        g_gaps = std::fopen((out + "/audio_huecos.tsv").c_str(), "w");
        p.enqueued = enqueued;
    }
    rt::android::set_audio_platform(&p);
}

void audio_suspend(bool on) {
    std::lock_guard<std::mutex> l(g_mu);
    g_suspended = on;
    apply();
}

std::string audio_report() {
    char b[512];
    std::snprintf(b, sizeof b, "\naudio dado al dispositivo: %.1f s; underruns: %llu (%.1f ms de silencio)\n"
                  "hilo de audio tarde: %llu veces (máximo entre peticiones %.1f ms); mezclador lento: %llu (máximo %.1f ms)\n",
                  g_given / (48000.0 * g_frame_bytes), (unsigned long long)g_underruns, g_silence / (48.0 * g_frame_bytes),
                  (unsigned long long)g_late, g_late_max / 1e6, (unsigned long long)g_slow, g_slow_max / 1e6);
    return g_info + b;
}

}  // namespace host
