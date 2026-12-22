// bc7conv.hpp — de bloques ASTC a bloques BC7 en la CPU (M6). Lo usan el juego (texcache.cpp), pb3_cache y el banco.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace bc7 {

// Una región de un mip completo: w x h píxeles guardados en bloques ASTC de bw x bh, sin huecos entre filas.
struct Astc {
    int bw, bh, w, h;
    const uint8_t* blocks;
    size_t rows() const { return (size_t)(h + bh - 1) / bh; }
    size_t row_bytes() const { return (size_t)(w + bw - 1) / bw * 16; }
    size_t bytes() const { return rows() * row_bytes(); }
};
inline size_t bc7_row_bytes(int w) { return (size_t)(w + 3) / 4 * 16; }
inline size_t bc7_bytes(int w, int h) { return bc7_row_bytes(w) * ((size_t)(h + 3) / 4); }

// Codifica n bloques de 4x4 píxeles RGBA (64 bytes cada uno) en n bloques BC7.
using Encoder = void (*)(const uint8_t* rgba, size_t n, uint8_t* out);

// Cada franja de 120 filas (múltiplo común de 4 y de todas las alturas de bloque ASTC) se convierte por separado:
// unos 2 MB de RAM por hilo en lugar de la imagen RGBA entera.
constexpr int kStrip = 120;

// Decodifica con la regla de Mesa ((e<<8)|0x80), es decir, lo que el juego ve con vk_require_astc.
// y0 tiene que ser múltiplo de kStrip. rgba: w x rows x 4 bytes. false si astcenc no puede con los datos.
bool decode_rows(const Astc& a, int y0, int rows, uint8_t* rgba);
// Pasa una imagen RGBA de w x h a bloques BC7; los bloques incompletos repiten el último píxel.
void encode_rgba(Encoder e, const uint8_t* rgba, int w, int h, uint8_t* out);
// La conversión completa con `threads` hilos. false si falla (out queda a medias y no se puede usar).
bool convert(const Astc& a, Encoder e, int threads, uint8_t* out);
void decode_bc7(const uint8_t* bc7, int w, int h, int threads, uint8_t* rgba);   // solo para medir
void parallel_for(int n, int threads, const std::function<void(int)>& f);

// El codificador elegido y su nombre, que forma parte de la clave de la caché.
extern const char* const kEncoderName;
void encode_default(const uint8_t* rgba, size_t n, uint8_t* out);

// ---------------------------------------------------------------- ruta GPU (bc7gpu.cpp): ASTC -> RGBA8 -> BC7 en compute
// Los dos son de 8x8 con punto de entrada "main": astc_decode se lanza por píxeles y bc7_encode por bloques BC7.
struct Gpu {
    const uint32_t *decode, *encode;        // SPIR-V
    size_t decode_bytes, encode_bytes;
    std::vector<uint32_t> lut;              // binding 2 de astc_decode
};
const Gpu& gpu();

// ---------------------------------------------------------------- .amct del juego (amct.cpp: enlaza guest_lzma y rt)
void amct_init(const char* so);   // libpayback3.so, antes de leer datos
struct Amct { int format = 0, w = 0, h = 0, mips = 0, bw = 0, bh = 0; std::vector<uint8_t> data; };
// Lee la cabecera y, con data = true, descomprime (LZMA). Lanza std::runtime_error. bw = 0 si no es ASTC.
Amct read_amct(const std::string& path, bool data);

}  // namespace bc7
