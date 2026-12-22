// test_opus — prueba diferencial B.
//
// 1. Genera audio sintético (voz y música, mono/estéreo, 48 kHz) y lo codifica con el
//    codificador libopus del HOST a varios bitrates/duraciones de trama.
// 2. Decodifica los paquetes con el decodificador Opus del juego RECOMPILADO
//    (opus_decoder_get_size -> opus_decoder_init -> opus_decode).
// 3. Escribe paquetes y PCM para que tests/opus_oracle.py compare bit a bit con el ARM original
//    ejecutado en Unicorn.
// 4. Comprobación extra: SNR frente al decodificador libopus del host (no tiene por qué ser
//    bit-exacto: versión distinta y otra build).
//
// Uso: test_opus libpayback3.so DIR_SALIDA
#include <opus/opus.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "rt_count.hpp"
#include "rt_host.hpp"

namespace {

struct Stream {
    const char* name;
    bool voice;
    int channels, bitrate, application;
    int frame_ms10;    // duración de trama en décimas de ms (100 = 10 ms)
    int loss_every;    // 0 = sin pérdidas; N = se pierde 1 de cada N paquetes (PLC)
};

const Stream kStreams[] = {
    {"voz_mono_12k_20ms", true, 1, 12000, OPUS_APPLICATION_VOIP, 200, 0},
    {"voz_mono_24k_20ms", true, 1, 24000, OPUS_APPLICATION_VOIP, 200, 0},
    {"voz_estereo_32k_20ms", true, 2, 32000, OPUS_APPLICATION_VOIP, 200, 0},
    {"voz_mono_16k_20ms_perdidas", true, 1, 16000, OPUS_APPLICATION_VOIP, 200, 7},
    {"musica_mono_48k_20ms", false, 1, 48000, OPUS_APPLICATION_AUDIO, 200, 0},
    {"musica_estereo_96k_20ms", false, 2, 96000, OPUS_APPLICATION_AUDIO, 200, 0},
    {"musica_estereo_160k_10ms", false, 2, 160000, OPUS_APPLICATION_AUDIO, 100, 0},
    {"musica_estereo_64k_60ms", false, 2, 64000, OPUS_APPLICATION_AUDIO, 600, 0},
    {"musica_mono_256k_2.5ms", false, 1, 256000, OPUS_APPLICATION_RESTRICTED_LOWDELAY, 25, 0},
};
constexpr int kRate = 48000;
constexpr double kSeconds = 3.0;
constexpr double kPi = 3.14159265358979323846;

// Generador pseudoaleatorio determinista (xorshift64).
struct Rng {
    uint64_t s = 0x9E3779B97F4A7C15ull;
    double next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (double)(s >> 11) / (double)(1ull << 53) * 2 - 1; }
};

// "Voz": tono glotal (armónicos) con f0 variable, filtrado por 3 formantes que se mueven,
// sílabas a ~4 Hz, pausas, y algo de ruido de aspiración.
std::vector<int16_t> make_voice(int ch, Rng& rng) {
    int n = (int)(kSeconds * kRate);
    std::vector<int16_t> out(n * ch);
    double phase = 0;
    for (int i = 0; i < n; i++) {
        double t = (double)i / kRate;
        double f0 = 140 + 50 * std::sin(2 * kPi * 0.7 * t) + 15 * std::sin(2 * kPi * 3.1 * t);
        phase += 2 * kPi * f0 / kRate;
        double F[3] = {500 + 300 * std::sin(2 * kPi * 1.3 * t), 1500 + 600 * std::sin(2 * kPi * 0.9 * t + 1), 2600};
        double s = 0;
        for (int h = 1; h * f0 < 7000; h++) {
            double fh = h * f0, a = 0;
            for (double fk : F) a += 1.0 / (1 + std::pow((fh - fk) / 120, 2));
            s += a * std::sin(h * phase) / h;
        }
        double syl = std::max(0.0, std::sin(2 * kPi * 4 * t));
        if (std::fmod(t, 1.0) > 0.8) syl = 0;   // pausa
        s = s * syl * 0.35 + rng.next() * 0.01 * syl;
        for (int c = 0; c < ch; c++) out[i * ch + c] = (int16_t)std::lrint(std::clamp(s * (c ? 0.8 : 1.0), -1.0, 1.0) * 32000);
    }
    return out;
}

// "Música": acordes (con armónicos), bombo cada 0,5 s, charles (ruido) cada 0,25 s y
// paneo estéreo distinto por voz.
std::vector<int16_t> make_music(int ch, Rng& rng) {
    int n = (int)(kSeconds * kRate);
    std::vector<int16_t> out(n * ch);
    const double chords[4][3] = {{261.6, 329.6, 392.0}, {220.0, 261.6, 329.6}, {174.6, 220.0, 261.6}, {196.0, 246.9, 293.7}};
    for (int i = 0; i < n; i++) {
        double t = (double)i / kRate;
        const double* ch3 = chords[(int)(t / 0.75) % 4];
        double L = 0, R = 0;
        for (int k = 0; k < 3; k++) {
            double v = 0;
            for (int h = 1; h <= 4; h++) v += std::sin(2 * kPi * ch3[k] * h * t) / (h * h);
            double pan = 0.2 + 0.3 * k;
            L += v * (1 - pan) * 0.25;
            R += v * pan * 0.25;
        }
        double tk = std::fmod(t, 0.5), th = std::fmod(t, 0.25);
        double kick = std::sin(2 * kPi * (60 + 40 * std::exp(-tk * 30)) * tk) * std::exp(-tk * 12) * 0.5;
        double hat = rng.next() * std::exp(-th * 60) * 0.15;
        L += kick + hat * 0.6;
        R += kick + hat;
        out[i * ch] = (int16_t)std::lrint(std::clamp(ch == 1 ? (L + R) / 2 : L, -1.0, 1.0) * 32000);
        if (ch == 2) out[i * ch + 1] = (int16_t)std::lrint(std::clamp(R, -1.0, 1.0) * 32000);
    }
    return out;
}

template <class T> void put(std::ofstream& f, T v) { f.write(reinterpret_cast<const char*>(&v), sizeof v); }

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) { std::fprintf(stderr, "uso: %s SO DIR_SALIDA\n", argv[0]); return 2; }
    std::filesystem::create_directories(argv[2]);
    std::string dir = argv[2];
    rt::check_target(argv[1]);
    rt::load_image(argv[1]);
    rt::Ctx* c = rt::new_ctx();
    const uint64_t f_get_size = rt::export_addr("opus_decoder_get_size");
    const uint64_t f_init = rt::export_addr("opus_decoder_init");
    const uint64_t f_decode = rt::export_addr("opus_decode");
    std::printf("libopus del host: %s\n", opus_get_version_string());

    // Formato de packets.bin (lo lee opus_oracle.py):
    //   "OPKT" u32 nstreams; por stream: u32 canales, u32 muestras_por_trama, u32 npaquetes,
    //   y por paquete: i32 longitud (-1 = perdido) + bytes.
    // pcm_recomp.bin: por paquete, i32 retorno de opus_decode + retorno*canales int16.
    std::ofstream pk(dir + "/packets.bin", std::ios::binary), pcmf(dir + "/pcm_recomp.bin", std::ios::binary);
    pk.write("OPKT", 4);
    put<uint32_t>(pk, std::size(kStreams));
    Rng rng;
    int failures = 0;
    double dec_secs = 0;      // tiempo dentro de opus_decode recompilado (para comparar modos de memoria)
    size_t dec_samples = 0;   // muestras decodificadas (todas las canales)
    for (const Stream& S : kStreams) {
        std::vector<int16_t> in = S.voice ? make_voice(S.channels, rng) : make_music(S.channels, rng);
        int frame = kRate * S.frame_ms10 / 10000;
        int err;
        OpusEncoder* enc = opus_encoder_create(kRate, S.channels, S.application, &err);
        opus_encoder_ctl(enc, OPUS_SET_BITRATE(S.bitrate));
        opus_encoder_ctl(enc, OPUS_SET_COMPLEXITY(10));
        OpusDecoder* host_dec = opus_decoder_create(kRate, S.channels, &err);

        // Decodificador recompilado: la memoria del estado se pide con malloc del host.
        c->x[0] = S.channels;
        uint64_t size = rt::call(c, rt::g_base + f_get_size) & 0xffffffff;
        void* st = std::calloc(1, size);
        c->x[0] = reinterpret_cast<uint64_t>(st);
        c->x[1] = kRate;
        c->x[2] = S.channels;
        int init = (int)rt::call(c, rt::g_base + f_init);
        if (init != 0) { std::printf("%s: opus_decoder_init devolvió %d\n", S.name, init); return 1; }

        int npk = (int)(in.size() / S.channels / frame);
        put<uint32_t>(pk, S.channels);
        put<uint32_t>(pk, frame);
        put<uint32_t>(pk, npk);
        std::vector<int16_t> out_g(5760 * 2), out_h(5760 * 2);
        double sig = 0, noise = 0;
        size_t total = 0;
        for (int p = 0; p < npk; p++) {
            unsigned char data[1500];
            int len = opus_encode(enc, &in[(size_t)p * frame * S.channels], frame, data, sizeof data);
            bool lost = S.loss_every && p % S.loss_every == S.loss_every - 1;
            put<int32_t>(pk, lost ? -1 : len);
            if (!lost) pk.write(reinterpret_cast<char*>(data), len);

            c->x[0] = reinterpret_cast<uint64_t>(st);
            c->x[1] = lost ? 0 : reinterpret_cast<uint64_t>(data);
            c->x[2] = lost ? 0 : len;
            c->x[3] = reinterpret_cast<uint64_t>(out_g.data());
            c->x[4] = lost ? frame : 5760;
            c->x[5] = 0;
            auto t0 = std::chrono::steady_clock::now();
            int ng = (int)rt::call(c, rt::g_base + f_decode);
            dec_secs += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (ng > 0) dec_samples += (size_t)ng * S.channels;
            int nh = opus_decode(host_dec, lost ? nullptr : data, lost ? 0 : len, out_h.data(), lost ? frame : 5760, 0);
            put<int32_t>(pcmf, ng);
            if (ng > 0) pcmf.write(reinterpret_cast<char*>(out_g.data()), (size_t)ng * S.channels * 2);
            if (ng != nh) { std::printf("%s: paquete %d, recompilado=%d host=%d muestras\n", S.name, p, ng, nh); failures++; continue; }
            for (int i = 0; i < ng * S.channels; i++) {
                double a = out_h[i], d = (double)out_g[i] - out_h[i];
                sig += a * a;
                noise += d * d;
            }
            total += ng;
        }
        double snr = noise == 0 ? INFINITY : 10 * std::log10(sig / noise);
        std::printf("%-30s %3d paquetes, %6zu muestras/canal, SNR frente a libopus host: %s dB\n", S.name, npk, total,
                    std::isinf(snr) ? "inf (idéntico)" : std::to_string(snr).c_str());
        // Umbral de cordura (no de exactitud): por debajo de 20 dB algo va mal.
        if (snr < 20) failures++;
        opus_encoder_destroy(enc);
        opus_decoder_destroy(host_dec);
        std::free(st);
    }
    std::printf("\nopus_decode recompilado: %.3f s, %.2f Mmuestras/s\n", dec_secs, dec_samples / dec_secs / 1e6);
    std::printf(failures ? "\nFALLO de cordura frente a libopus del host\n" : "\ncordura OK; la comparación bit a bit la hace opus_oracle.py\n");
    if (const char* k = std::getenv("PB3_COUNTS")) rt::write_counts(k);   // build de recomp --count
    return failures ? 1 : 0;
}
