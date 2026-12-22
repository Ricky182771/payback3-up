// test_lzma — prueba diferencial A.
//
// Descomprime cada asset del APK con la función LZMA "alone" del juego RECOMPILADA
// (lzma_alone, por nombre en targets/<versión>.toml: bool lzma_alone(src, srcLen, dst, dstLen)) y compara el resultado byte a byte
// con la referencia de out/decomp/ (descomprimida en el análisis previo con el lzma de Python).
//
// Uso: test_lzma libpayback3.so DIR_ASSETS DIR_REFERENCIA [DIR_SALIDA]
#include <algorithm>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>

#include "rt_count.hpp"
#include "rt_host.hpp"
#include "target.hpp"

namespace fs = std::filesystem;

static std::vector<uint8_t> read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "uso: %s SO ASSETS REFERENCIA [SALIDA]\n", argv[0]); return 2; }
    rt::check_target(argv[1]);
    rt::load_image(argv[1]);
    const uint64_t kLzmaAlone = g::lzma_alone;
    rt::Ctx* c = rt::new_ctx();
    fs::path assets = argv[2], ref = argv[3];
    int ok = 0, bad = 0, not_lzma = 0, no_ref = 0;
    double secs = 0;
    double out_bytes = 0;
    std::vector<fs::path> files;
    for (auto& e : fs::recursive_directory_iterator(assets)) if (e.is_regular_file()) files.push_back(e.path());
    std::sort(files.begin(), files.end());
    for (auto& path : files) {
        fs::path rel = fs::relative(path, assets);
        std::vector<uint8_t> src = read_file(path);
        uint64_t out_len = 0;
        if (src.size() >= 13) std::memcpy(&out_len, src.data() + 5, 8);
        // Cabecera LZMA-alone: props (1) + dictSize (4) + tamaño descomprimido (8).
        // Descarta lo que claramente no es LZMA (tamaño absurdo).
        if (src.size() < 13 || out_len == 0 || out_len > (1ull << 30)) { not_lzma++; continue; }
        std::vector<uint8_t> dst(out_len);
        c->x[0] = reinterpret_cast<uint64_t>(src.data());
        c->x[1] = src.size();
        c->x[2] = reinterpret_cast<uint64_t>(dst.data());
        c->x[3] = out_len;
        auto t0 = std::chrono::steady_clock::now();
        bool res = (rt::call(c, rt::g_base + kLzmaAlone) & 0xff) != 0;
        secs += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (res) out_bytes += out_len;
        if (!res) { not_lzma++; std::printf("NO-LZMA  %s (props=0x%02x, la función devolvió false)\n", rel.c_str(), src[0]); continue; }
        if (argc > 4) {
            fs::path o = fs::path(argv[4]) / rel;
            fs::create_directories(o.parent_path());
            std::ofstream(o, std::ios::binary).write(reinterpret_cast<char*>(dst.data()), dst.size());
        }
        fs::path r = ref / rel;
        if (!fs::exists(r)) { no_ref++; std::printf("SIN-REF  %s (props=0x%02x, %zu bytes)\n", rel.c_str(), src[0], dst.size()); continue; }
        std::vector<uint8_t> want = read_file(r);
        if (want == dst) { ok++; std::printf("OK       %s (%zu -> %zu)\n", rel.c_str(), src.size(), dst.size()); }
        else {
            bad++;
            size_t i = 0;
            while (i < want.size() && i < dst.size() && want[i] == dst[i]) i++;
            std::printf("DISTINTO %s: primer byte distinto en %zu\n", rel.c_str(), i);
        }
    }
    std::printf("\nresumen: %d iguales, %d distintos, %d sin referencia, %d no-LZMA; %.2f s dentro del código recompilado (%.1f MB/s de salida)\n",
                ok, bad, no_ref, not_lzma, secs, out_bytes / secs / 1e6);
    if (const char* k = std::getenv("PB3_COUNTS")) rt::write_counts(k);   // build de recomp --count
    return bad ? 1 : 0;   // los "sin referencia" (lc+lp>4) los verifica tests/lzma_oracle.py contra Unicorn
}
