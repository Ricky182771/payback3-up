// bc7gpu.cpp — shaders y tablas de la ruta GPU (M6). Los .spv salen de tools/bc7/gpu/generar.py.
#include "bc7conv.hpp"
#include "texcompress_astc_luts.h"   // Mesa (MIT)

#pragma clang diagnostic ignored "-Wc23-extensions"

namespace bc7 {
namespace {
alignas(4) const unsigned char kDecode[] = {
#embed "gpu/astc_decode.spv"
};
alignas(4) const unsigned char kEncode[] = {
#embed "gpu/bc7_encode.spv"
};
}  // namespace

const Gpu& gpu() {
    static const Gpu g = [] {
        Gpu x{reinterpret_cast<const uint32_t*>(kDecode), reinterpret_cast<const uint32_t*>(kEncode), sizeof kDecode, sizeof kEncode, {}};
        auto& t = Granite::get_astc_luts();
        // Mismo orden que las constantes LUT_* de astc_decode.wgsl. Cuantizador: bits | trits << 4 | quints << 5 | desplazamiento << 8.
        auto quant = [&](const auto* q) { x.lut.push_back((uint32_t)q[0] | (uint32_t)q[1] << 4 | (uint32_t)q[2] << 5 | (uint32_t)q[3] << 8); };
        for (auto& pairs : t.color_endpoint.lut) for (auto& q : pairs) quant(q);
        x.lut.insert(x.lut.end(), std::begin(t.color_endpoint.unquant_lut), std::end(t.color_endpoint.unquant_lut));
        for (auto& q : t.weights.lut) quant(q);
        x.lut.insert(x.lut.end(), std::begin(t.weights.unquant_lut), std::end(t.weights.unquant_lut));
        x.lut.insert(x.lut.end(), std::begin(t.integer.trits_quints), std::end(t.integer.trits_quints));
        return x;
    }();
    return g;
}

}  // namespace bc7
