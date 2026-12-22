// bc7conv.cpp — ver bc7conv.hpp. astcenc (Arm, Apache-2.0) decodifica; bc7f (Binomial, Apache-2.0) codifica.
#include "bc7conv.hpp"

#include <astcenc.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>

#include "transcoder/basisu_transcoder.h"
#include "transcoder/basisu_transcoder_internal.h"

namespace bc7 {

namespace {
// Los contextos de astcenc tardan milisegundos en crearse: se reutilizan entre llamadas e hilos.
std::mutex g_mu;
std::multimap<int, astcenc_context*> g_free;
astcenc_context* take(int bw, int bh) {
    {
        std::lock_guard<std::mutex> l(g_mu);
        if (auto it = g_free.find(bw << 8 | bh); it != g_free.end()) { auto* c = it->second; g_free.erase(it); return c; }
    }
    astcenc_config cfg;
    astcenc_context* c = nullptr;
    // Perfil sRGB: expande los cuatro canales con (e<<8)|0x80, como Mesa en todos los formatos.
    if (astcenc_config_init(ASTCENC_PRF_LDR_SRGB, bw, bh, 1, ASTCENC_PRE_FASTEST, ASTCENC_FLG_DECOMPRESS_ONLY, &cfg) != ASTCENC_SUCCESS) return nullptr;
    return astcenc_context_alloc(&cfg, 1, &c, nullptr) == ASTCENC_SUCCESS ? c : nullptr;
}
void give(int bw, int bh, astcenc_context* c) {
    std::lock_guard<std::mutex> l(g_mu);
    g_free.insert({bw << 8 | bh, c});
}
}  // namespace

bool decode_rows(const Astc& a, int y0, int rows, uint8_t* rgba) {
    astcenc_context* c = take(a.bw, a.bh);
    if (!c) return false;
    void* slice = rgba;
    astcenc_image img{(unsigned)a.w, (unsigned)rows, 1, ASTCENC_TYPE_U8, &slice};
    const astcenc_swizzle sw{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
    size_t first = (size_t)(y0 / a.bh), n = (size_t)(rows + a.bh - 1) / a.bh;
    bool ok = astcenc_decompress_image(c, a.blocks + first * a.row_bytes(), n * a.row_bytes(), &img, &sw, 0) == ASTCENC_SUCCESS;
    astcenc_decompress_reset(c);
    give(a.bw, a.bh, c);
    return ok;
}

void encode_rgba(Encoder e, const uint8_t* rgba, int w, int h, uint8_t* out) {
    constexpr int N = 64;   // bloques por llamada
    uint8_t px[N * 64];
    int bx = (w + 3) / 4, by = (h + 3) / 4;
    for (int y = 0; y < by; y++)
        for (int x = 0; x < bx; x += N) {
            int n = std::min(N, bx - x);
            for (int k = 0; k < n; k++)
                for (int j = 0; j < 4; j++) {
                    const uint8_t* row = rgba + (size_t)std::min(y * 4 + j, h - 1) * w * 4;
                    for (int i = 0; i < 4; i++) std::memcpy(px + k * 64 + j * 16 + i * 4, row + std::min((x + k) * 4 + i, w - 1) * 4, 4);
                }
            e(px, n, out + ((size_t)y * bx + x) * 16);
        }
}

void parallel_for(int n, int threads, const std::function<void(int)>& f) {
    std::atomic<int> next{0};
    auto work = [&] { for (int i; (i = next.fetch_add(1)) < n;) f(i); };
    std::vector<std::thread> t;
    for (int i = 1; i < std::min(threads, n); i++) t.emplace_back(work);
    work();
    for (auto& x : t) x.join();
}

void decode_bc7(const uint8_t* bc7, int w, int h, int threads, uint8_t* rgba) {
    parallel_for((h + 3) / 4, threads, [&](int by) {
        for (int bx = 0; bx < (w + 3) / 4; bx++) {
            basist::color_rgba px[16];
            basist::bc7u::unpack_bc7(bc7 + ((size_t)by * ((w + 3) / 4) + bx) * 16, px);
            for (int i = 0; i < 16; i++)
                if (int x = bx * 4 + i % 4, y = by * 4 + i / 4; x < w && y < h) std::memcpy(rgba + ((size_t)y * w + x) * 4, &px[i], 4);
        }
    });
}

bool convert(const Astc& a, Encoder e, int threads, uint8_t* out) {
    std::atomic<bool> ok{true};
    parallel_for((a.h + kStrip - 1) / kStrip, threads, [&](int i) {
        int y0 = i * kStrip, rows = std::min(kStrip, a.h - y0);
        std::vector<uint8_t> rgba((size_t)a.w * rows * 4);
        if (!decode_rows(a, y0, rows, rgba.data())) { ok = false; return; }
        encode_rgba(e, rgba.data(), a.w, rows, out + (size_t)(y0 / 4) * bc7_row_bytes(a.w));
    });
    return ok;
}

const char* const kEncoderName = "bc7f-parcial-1";
void encode_default(const uint8_t* rgba, size_t n, uint8_t* out) {
    static std::once_flag once;
    // No basta bc7f::init: sin las tablas del modo 5, los bloques de un color liso salen negros.
    std::call_once(once, basist::basisu_transcoder_init);
    for (size_t i = 0; i < n; i++)
        basist::bc7f::fast_pack_bc7_auto_rgba(out + i * 16, reinterpret_cast<const basist::color_rgba*>(rgba + i * 64), basist::bc7f::cPackBC7FlagDefaultPartiallyAnalytical);
}

}  // namespace bc7
