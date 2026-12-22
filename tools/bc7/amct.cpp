// amct.cpp — texturas del juego (.amct): cabecera de 20 bytes y bloques ASTC en LZMA. Algunas usan lc + lp > 4, que liblzma
// no admite: las descomprime la función del propio juego, recompilada en M1 (guest_lzma).
#include <cstring>
#include <fstream>
#include <stdexcept>

#include "bc7conv.hpp"
#include "rt_host.hpp"
#include "target.hpp"

namespace bc7 {

void amct_init(const char* so) {
    rt::check_target(so);
    rt::load_image(so);
}

Amct read_amct(const std::string& path, bool data) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("no se puede abrir " + path);
    uint8_t h[20];
    if (!in.read(reinterpret_cast<char*>(h), 20) || std::memcmp(h, "TCMA", 4)) throw std::runtime_error(path + ": no es un .amct");
    static const uint8_t k[12][2] = {{4, 4}, {5, 4}, {5, 5}, {6, 5}, {6, 6}, {8, 5}, {8, 6}, {8, 8}, {10, 8}, {10, 10}, {12, 10}, {12, 12}};
    Amct a;
    uint32_t payload;
    std::memcpy(&payload, h + 8, 4);
    a.format = h[12];
    a.mips = h[15];
    a.w = h[16] | h[17] << 8;
    a.h = h[18] | h[19] << 8;
    if (a.format == 5) {
        if (h[13] >= 12 || !a.w || !a.h) throw std::runtime_error(path + ": cabecera no válida");
        a.bw = k[h[13]][0], a.bh = k[h[13]][1];
    }
    if (!data || !a.bw) return a;
    std::vector<uint8_t> z(payload);
    if (payload < 13 || !in.read(reinterpret_cast<char*>(z.data()), payload)) throw std::runtime_error(path + ": datos cortados");
    uint64_t n = 0;
    std::memcpy(&n, z.data() + 5, 8);
    if (n < Astc{a.bw, a.bh, a.w, a.h, nullptr}.bytes() || n > (64u << 20)) throw std::runtime_error(path + ": tamaño descomprimido no válido");
    a.data.resize(n);
    static const uint64_t lzma = rt::g_base + g::lzma_alone;   // bool lzma_alone(src, n, dst, n)
    thread_local rt::Ctx* c = rt::new_ctx();
    c->x[0] = reinterpret_cast<uint64_t>(z.data()), c->x[1] = z.size(), c->x[2] = reinterpret_cast<uint64_t>(a.data.data()), c->x[3] = n;
    if (!(rt::call(c, lzma) & 0xff)) throw std::runtime_error(path + ": LZMA dañado");
    return a;
}

}  // namespace bc7
