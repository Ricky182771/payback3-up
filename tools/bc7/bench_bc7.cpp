// bench_bc7.cpp — comparación de codificadores BC7 (M6, tarea 1) y recuento de texturas (tarea 0a).
//   bench_bc7 cuenta DIR                    una línea por .amct: formato, bloque, tamaño, rango de alfa, hash de los bloques
//   bench_bc7 mide DIR SALIDA NOMBRE...     recorte central de hasta 2048x2048 de cada textura con cada codificador:
//                                           Mtexels/s (8 hilos, solo codificar), PSNR y SSIM de RGB y alfa; en SALIDA, los recortes peores
#include <png.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "bc7conv.hpp"
#include "bc7decomp.h"
#include "encoder/basisu_bc7e_scalar.h"
#include "transcoder/basisu_transcoder.h"
#include "transcoder/basisu_transcoder_internal.h"
#ifdef PB3_ISPC
#include "bc7e_ispc.h"
#include "ispc_texcomp.h"
#endif

namespace fs = std::filesystem;
using Img = std::vector<uint8_t>;

template <uint32_t F> void enc_bc7f(const uint8_t* p, size_t n, uint8_t* o) {
    for (size_t i = 0; i < n; i++) basist::bc7f::fast_pack_bc7_auto_rgba(o + i * 16, reinterpret_cast<const basist::color_rgba*>(p + i * 64), F);
}
template <void (*Init)(bc7e_scalar::bc7e_compress_block_params*, bool)> void enc_bc7e_s(const uint8_t* p, size_t n, uint8_t* o) {
    static const auto params = [] { bc7e_scalar::bc7e_compress_block_params x; Init(&x, false); return x; }();
    bc7e_scalar::bc7e_compress_blocks((uint32_t)n, reinterpret_cast<uint64_t*>(o), reinterpret_cast<const uint32_t*>(p), &params);
}
#ifdef PB3_ISPC
template <void (*Init)(ispc::bc7e_compress_block_params*, bool)> void enc_bc7e(const uint8_t* p, size_t n, uint8_t* o) {
    static const auto params = [] { ispc::bc7e_compress_block_params x; Init(&x, false); return x; }();
    ispc::bc7e_compress_blocks((uint32_t)n, reinterpret_cast<uint64_t*>(o), reinterpret_cast<const uint32_t*>(p), &params);
}
// ispc_texcomp trabaja con superficies: los n bloques se ponen en una fila de 4n x 4.
template <void (*Opaque)(bc7_enc_settings*), void (*Alpha)(bc7_enc_settings*)> void enc_texcomp(const uint8_t* p, size_t n, uint8_t* o) {
    static const auto s = [] { std::pair<bc7_enc_settings, bc7_enc_settings> x; Opaque(&x.first); Alpha(&x.second); return x; }();
    std::vector<uint8_t> row(n * 64);
    bool alpha = false;
    for (size_t k = 0; k < n; k++)
        for (int j = 0; j < 4; j++) std::memcpy(row.data() + (j * n + k) * 16, p + k * 64 + j * 16, 16);
    for (size_t i = 3; i < n * 64; i += 4) alpha |= p[i] != 255;
    rgba_surface sf{row.data(), (int)n * 4, 4, (int)n * 16};
    bc7_enc_settings st = alpha ? s.second : s.first;
    CompressBlocksBC7(&sf, o, &st);
}
#endif

struct Cand { const char* name; bc7::Encoder f; };
const Cand kCands[] = {
    {"bc7f fastest", enc_bc7f<basist::bc7f::cPackBC7FlagDefaultFastest>},
    {"bc7f faster", enc_bc7f<basist::bc7f::cPackBC7FlagDefaultFaster>},
    {"bc7f fast", enc_bc7f<basist::bc7f::cPackBC7FlagDefaultFast>},
    {"bc7f default", enc_bc7f<basist::bc7f::cPackBC7FlagDefault>},
    {"bc7f parcial", enc_bc7f<basist::bc7f::cPackBC7FlagDefaultPartiallyAnalytical>},
    {"bc7f no analítico", enc_bc7f<basist::bc7f::cPackBC7FlagDefaultNonAnalytical>},
#ifdef PB3_ISPC
    {"bc7e.ispc ultrafast", enc_bc7e<ispc::bc7e_compress_block_params_init_ultrafast>},
    {"bc7e.ispc veryfast", enc_bc7e<ispc::bc7e_compress_block_params_init_veryfast>},
    {"bc7e.ispc fast", enc_bc7e<ispc::bc7e_compress_block_params_init_fast>},
    {"bc7e.ispc basic", enc_bc7e<ispc::bc7e_compress_block_params_init_basic>},
    {"ispc_texcomp ultrafast", enc_texcomp<GetProfile_ultrafast, GetProfile_alpha_ultrafast>},
    {"ispc_texcomp veryfast", enc_texcomp<GetProfile_veryfast, GetProfile_alpha_veryfast>},
    {"ispc_texcomp fast", enc_texcomp<GetProfile_fast, GetProfile_alpha_fast>},
    {"ispc_texcomp basic", enc_texcomp<GetProfile_basic, GetProfile_alpha_basic>},
#else
    {"bc7e (C++) ultrafast", enc_bc7e_s<bc7e_scalar::bc7e_compress_block_params_init_ultrafast>},
    {"bc7e (C++) veryfast", enc_bc7e_s<bc7e_scalar::bc7e_compress_block_params_init_veryfast>},
    {"bc7e (C++) fast", enc_bc7e_s<bc7e_scalar::bc7e_compress_block_params_init_fast>},
    {"bc7e (C++) basic", enc_bc7e_s<bc7e_scalar::bc7e_compress_block_params_init_basic>},
#endif
};

double psnr(const Img& a, const Img& b, int c0, int c1) {
    uint64_t s = 0, n = 0;
    for (size_t i = 0; i < a.size(); i += 4) for (int c = c0; c < c1; c++) { int d = a[i + c] - b[i + c]; s += (uint64_t)(d * d); n++; }
    return s ? 10 * std::log10(255.0 * 255.0 * n / s) : 99;
}
// SSIM medio de los canales pedidos, con ventanas de 8x8 cada 4 píxeles.
double ssim(const Img& a, const Img& b, int w, int h, int c0, int c1) {
    const double C1 = 6.5025, C2 = 58.5225;
    std::vector<double> rows((size_t)std::max(1, (h - 4) / 4));
    bc7::parallel_for((int)rows.size(), 8, [&](int r) {
        double t = 0; int n = 0;
        for (int x = 0; x + 8 <= w; x += 4)
            for (int c = c0; c < c1; c++) {
                int sa = 0, sb = 0, aa = 0, bb = 0, ab = 0;
                for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) {
                    size_t k = ((size_t)std::min(r * 4 + j, h - 1) * w + x + i) * 4 + c;
                    int p = a[k], q = b[k];
                    sa += p, sb += q, aa += p * p, bb += q * q, ab += p * q;
                }
                double ma = sa / 64.0, mb = sb / 64.0, va = aa / 64.0 - ma * ma, vb = bb / 64.0 - mb * mb, co = ab / 64.0 - ma * mb;
                t += (2 * ma * mb + C1) * (2 * co + C2) / ((ma * ma + mb * mb + C1) * (va + vb + C2)); n++;
            }
        rows[r] = n ? t / n : 1;
    });
    double s = 0;
    for (double x : rows) s += x;
    return s / rows.size();
}
Img unpack(const Img& bc, int w, int h) {
    Img o((size_t)w * h * 4);
    bc7::parallel_for(h / 4, 8, [&](int y) {
        for (int x = 0; x < w / 4; x++) {
            bc7decomp::color_rgba px[16];
            bc7decomp::unpack_bc7(&bc[((size_t)y * (w / 4) + x) * 16], px);
            for (int j = 0; j < 4; j++) std::memcpy(&o[((size_t)(y * 4 + j) * w + x * 4) * 4], px + j * 4, 16);
        }
    });
    return o;
}
void png(const std::string& path, int w, int h, const Img& rgba) {
    png_image im{};
    im.version = PNG_IMAGE_VERSION, im.width = w, im.height = h, im.format = PNG_FORMAT_RGBA;
    png_image_write_to_file(&im, path.c_str(), 0, rgba.data(), 0, nullptr);
}
// La ventana de 64x64 con más error: referencia | BC7 | diferencia x8, y debajo el alfa en gris, ampliado 4 veces.
void worst_crop(const std::string& path, const Img& a, const Img& b, int w, int h) {
    int bx = 0, by = 0; uint64_t best = 0;
    for (int y = 0; y + 64 <= h; y += 32) for (int x = 0; x + 64 <= w; x += 32) {
        uint64_t s = 0;
        for (int j = 0; j < 64; j++) for (int i = 0; i < 256; i++) { int d = a[((size_t)(y + j) * w + x) * 4 + i] - b[((size_t)(y + j) * w + x) * 4 + i]; s += (uint64_t)(d * d); }
        if (s > best) best = s, bx = x, by = y;
    }
    const int Z = 4, S = 64 * Z;
    Img o((size_t)S * 3 * S * 2 * 4, 255);
    for (int y = 0; y < S * 2; y++) for (int x = 0; x < S * 3; x++) {
        size_t k = ((size_t)(by + y % S / Z) * w + bx + x % S / Z) * 4;
        uint8_t* p = &o[((size_t)y * S * 3 + x) * 4];
        for (int c = 0; c < 3; c++) {
            int q = y < S ? c : 3, va = a[k + q], vb = b[k + q];
            p[c] = (uint8_t)(x < S ? va : x < 2 * S ? vb : std::min(255, std::abs(va - vb) * 8));
        }
    }
    png(path, S * 3, S * 2, o);
}
uint64_t fnv(const uint8_t* p, size_t n) {   // como vk_tex.inc
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i + 8 <= n; i += 8) { uint64_t v; std::memcpy(&v, p + i, 8); h = (h ^ v) * 1099511628211ull; h ^= h >> 29; }
    return h;
}

int main(int argc, char** argv) {
    const char* so = std::getenv("GAME_SO");
    if (!so) { std::fprintf(stderr, "falta GAME_SO (scripts/env.sh)\n"); return 1; }
    bc7::amct_init(so);
    // Un bloque liso tiene que volver casi igual (bc7f lo deja negro si faltan sus tablas).
    {
        uint8_t px[64], o[16];
        bc7decomp::color_rgba d[16];
        for (int i = 0; i < 64; i++) px[i] = i % 4 == 3 ? 255 : 128;
        bc7::encode_default(px, 1, o);
        if (!bc7decomp::unpack_bc7(o, d) || std::abs(d[0].r - 128) > 1 || d[0].a != 255) { std::fprintf(stderr, "bc7f: el bloque liso sale mal\n"); return 1; }
    }
    bc7e_scalar::bc7e_compress_block_init();
#ifdef PB3_ISPC
    ispc::bc7e_compress_block_init();
#endif
    std::string cmd = argc > 2 ? argv[1] : "";
    if (cmd == "cuenta") {
        std::vector<fs::path> v;
        for (auto& e : fs::recursive_directory_iterator(argv[2])) if (e.path().extension() == ".amct") v.push_back(e.path());
        std::sort(v.begin(), v.end());
        std::puts("# textura\tformato\tbloque\tancho\talto\tmips\tMtexels\talfa mín\talfa máx\thash de los bloques del mip 0");
        for (auto& p : v) {
            bc7::Amct a = bc7::read_amct(p, true);
            int lo = 255, hi = 0;
            uint64_t h = 0;
            if (a.bw) {
                bc7::Astc s{a.bw, a.bh, a.w, a.h, a.data.data()};
                h = fnv(s.blocks, s.bytes());
                Img px((size_t)a.w * bc7::kStrip * 4);
                for (int y = 0; y < a.h; y += bc7::kStrip) {
                    int r = std::min(bc7::kStrip, a.h - y);
                    if (!bc7::decode_rows(s, y, r, px.data())) { std::fprintf(stderr, "%s: ASTC no válido\n", p.c_str()); return 1; }
                    for (size_t i = 3; i < (size_t)a.w * r * 4; i += 4) lo = std::min<int>(lo, px[i]), hi = std::max<int>(hi, px[i]);
                }
            }
            std::printf("%s\t%d\t%dx%d\t%d\t%d\t%d\t%.3f\t%d\t%d\t%016llx\n", p.stem().c_str(), a.format, a.bw, a.bh, a.w, a.h, a.mips, a.w * a.h / 1e6, lo, hi, (unsigned long long)h);
        }
        return 0;
    }
    if (cmd != "mide" || argc < 5) { std::fprintf(stderr, "uso: bench_bc7 cuenta DIR | mide DIR SALIDA NOMBRE...\n"); return 1; }
    std::string dir = argv[2], out = argv[3];
    fs::create_directories(out);
    struct Tex { std::string name; int w, h; Img ref, blk; bool alpha; };
    std::vector<Tex> tex;
    double mt = 0;
    for (int i = 4; i < argc; i++) {
        bc7::Amct a = bc7::read_amct(dir + "/" + argv[i] + ".amct", true);
        bc7::Astc s{a.bw, a.bh, a.w, a.h, a.data.data()};
        Img full((size_t)a.w * a.h * 4);
        bc7::parallel_for((a.h + bc7::kStrip - 1) / bc7::kStrip, 8, [&](int k) { int y = k * bc7::kStrip; bc7::decode_rows(s, y, std::min(bc7::kStrip, a.h - y), &full[(size_t)y * a.w * 4]); });
        int w = std::min(a.w, 2048) & ~3, h = std::min(a.h, 2048) & ~3, x0 = (a.w - w) / 8 * 4, y0 = (a.h - h) / 8 * 4;
        Tex t{argv[i], w, h, Img((size_t)w * h * 4), Img((size_t)w * h * 4), false};
        for (int y = 0; y < h; y++) std::memcpy(&t.ref[(size_t)y * w * 4], &full[((size_t)(y0 + y) * a.w + x0) * 4], (size_t)w * 4);
        for (int b = 0; b < w * h / 16; b++) for (int j = 0; j < 4; j++) std::memcpy(&t.blk[(size_t)b * 64 + j * 16], &t.ref[((size_t)(b / (w / 4) * 4 + j) * w + b % (w / 4) * 4) * 4], 16);
        for (size_t k = 3; k < t.ref.size(); k += 4) t.alpha |= t.ref[k] != 255;
        mt += w * h / 1e6;
        tex.push_back(std::move(t));
    }
    std::FILE* det = std::fopen((out + "/detalle.tsv").c_str(), "w");
    if (!det) { std::perror("detalle.tsv"); return 1; }
    std::fprintf(det, "codificador\ttextura\talfa\tPSNR RGB\tPSNR A\tSSIM RGB\tSSIM A\tMtexels/s\n");
    std::printf("| Codificador (%d texturas, %.1f Mtexels) | Mtexels/s | PSNR RGB media | PSNR RGB peor | SSIM RGB peor | PSNR A peor | SSIM A peor |\n|---|---|---|---|---|---|---|\n", (int)tex.size(), mt);
    for (auto& c : kCands) {
        double secs = 0, ps = 0, wp = 99, ws = 1, wa = 99, wsa = 1;
        std::string wpn, wsn, wan, wsan;
        for (auto& t : tex) {
            size_t n = t.blk.size() / 64;
            Img bc(n * 16);
            auto run = [&] { bc7::parallel_for((int)((n + 1023) / 1024), 8, [&](int k) { size_t b = (size_t)k * 1024; for (size_t j = b; j < std::min(b + 1024, n); j += 64) c.f(&t.blk[j * 64], std::min<size_t>(64, n - j), &bc[j * 16]); }); };
            auto t0 = std::chrono::steady_clock::now();
            int reps = 0; double s = 0;
            do { run(); reps++; s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); } while (s < 0.1);
            s /= reps, secs += s;
            Img d = unpack(bc, t.w, t.h);
            double p = psnr(t.ref, d, 0, 3), q = ssim(t.ref, d, t.w, t.h, 0, 3), pa = psnr(t.ref, d, 3, 4), qa = ssim(t.ref, d, t.w, t.h, 3, 4);
            std::fprintf(det, "%s\t%s\t%s\t%.2f\t%.2f\t%.5f\t%.5f\t%.1f\n", c.name, t.name.c_str(), t.alpha ? "sí" : "no", p, pa, q, qa, t.w * t.h / 1e6 / s);
            ps += p;
            if (p < wp) wp = p, wpn = t.name;
            if (q < ws) ws = q, wsn = t.name;
            if (pa < wa) wa = pa, wan = t.name;
            if (qa < wsa) wsa = qa, wsan = t.name;
            std::string f = out + "/" + t.name + "." + c.name + ".png";
            std::replace(f.begin() + (long)out.size(), f.end(), ' ', '_');
            worst_crop(f, t.ref, d, t.w, t.h);
        }
        std::printf("| %s | %.0f | %.2f | %.2f (%s) | %.4f (%s) | %.2f (%s) | %.4f (%s) |\n", c.name, mt / secs, ps / tex.size(), wp, wpn.c_str(), ws, wsn.c_str(), wa, wan.c_str(), wsa, wsan.c_str());
        std::fflush(stdout);
    }
    std::fclose(det);
}
