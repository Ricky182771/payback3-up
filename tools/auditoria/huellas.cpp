// huellas.cpp — M8 5: busca trozos de ficheros del juego dentro de los ficheros del paquete.
//
//   huellas K W LISTA_PAQUETE LISTA_JUEGO > coincidencias.tsv
//
// LISTA_*: un fichero por línea. Se indexan TODAS las ventanas de K bytes del paquete (un hash de 64 bits por posición); de
// los ficheros del juego, que son mucho más grandes, solo la de hash mínimo de cada W ventanas seguidas ("winnowing"). Así
// cualquier trozo común de K + W - 1 bytes o más se encuentra siempre (contiene W ventanas seguidas del juego, y la elegida
// está indexada), y los de K a K + W - 2 casi siempre. Cada coincidencia se comprueba byte a byte y se alarga por los dos lados.
// Salida: "juego<TAB>posición<TAB>paquete<TAB>posición<TAB>longitud<TAB>bytes en hex (hasta 64)", una por trozo máximo.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace {

std::vector<uint8_t> leer(const std::string& ruta) {
    std::ifstream f(ruta, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
std::vector<std::string> lista(const char* ruta) {
    std::vector<std::string> v;
    std::ifstream f(ruta);
    for (std::string l; std::getline(f, l);)
        if (!l.empty()) v.push_back(l);
    return v;
}

// Hash polinómico rodante de K bytes (módulo 2^64, base impar): h(i+1) = h(i)*B - x[i]*B^K + x[i+K].
constexpr uint64_t kBase = 0x100000001b3ull;
struct Rodante {
    size_t k;
    uint64_t pot = 1;   // B^K
    explicit Rodante(size_t k_) : k(k_) { for (size_t i = 0; i < k; i++) pot *= kBase; }
    template <class F> void recorre(const std::vector<uint8_t>& d, F&& f) const {   // f(posición, hash)
        if (d.size() < k) return;
        uint64_t h = 0;
        for (size_t i = 0; i < k; i++) h = h * kBase + d[i];
        f(0, mezcla(h));
        for (size_t i = k; i < d.size(); i++) {
            h = h * kBase - d[i - k] * pot + d[i];
            f(i - k + 1, mezcla(h));
        }
    }
    static uint64_t mezcla(uint64_t x) {   // el hash rodante tiene bits bajos pobres: se mezclan antes de usarlo
        x ^= x >> 33, x *= 0xff51afd7ed558ccdull, x ^= x >> 33, x *= 0xc4ceb9fe1a85ec53ull, x ^= x >> 33;
        return x;
    }
};

// Relleno (ceros, 0xff, tablas repetidas): una ventana con 4 valores de byte distintos o menos no sirve de huella; coincide en
// todas partes. Un trozo de verdad que lo incluya se encuentra igual por sus otras ventanas.
bool relleno(const uint8_t* p, size_t k) {
    uint64_t vistos[4] = {};
    int n = 0;
    for (size_t i = 0; i < k; i++) {
        uint64_t& w = vistos[p[i] >> 6];
        const uint64_t b = 1ull << (p[i] & 63);
        if (!(w & b) && ++n > 4) return false;
        w |= b;
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 5) {
        std::fprintf(stderr, "uso: huellas K W LISTA_PAQUETE LISTA_JUEGO\n");
        return 2;
    }
    const size_t k = std::stoul(argv[1]), w = std::stoul(argv[2]);
    const Rodante rh(k);
    // Paquete: todo en memoria y todas sus ventanas indexadas (hash -> (fichero, posición)); unas pocas decenas de MB.
    std::vector<std::string> paq = lista(argv[3]);
    std::vector<std::vector<uint8_t>> pd;
    struct Entrada { uint64_t h; uint32_t f, p; };   // 16 bytes por ventana: un vector ordenado ocupa la mitad que un mapa
    std::vector<Entrada> indice;
    for (uint32_t i = 0; i < paq.size(); i++) {
        pd.push_back(leer(paq[i]));
        rh.recorre(pd.back(), [&](size_t p, uint64_t h) {
            if (!relleno(pd.back().data() + p, k)) indice.push_back({h, i, (uint32_t)p});
        });
    }
    std::sort(indice.begin(), indice.end(), [](auto& a, auto& b) { return a.h < b.h; });
    std::fprintf(stderr, "huellas: %zu ficheros del paquete, %zu ventanas de %zu bytes (sin las de relleno)\n", paq.size(), indice.size(), k);
    size_t juego_bytes = 0, candidatos = 0, trozos = 0;
    for (auto& ruta : lista(argv[4])) {
        const std::vector<uint8_t> d = leer(ruta);
        juego_bytes += d.size();
        // Winnowing: hashes de las ventanas en un anillo de W; se elige el mínimo (el de más a la derecha si empatan).
        std::vector<std::pair<uint64_t, size_t>> anillo;
        anillo.reserve(w);
        size_t elegido = SIZE_MAX;
        // (fichero del paquete, desplazamiento) -> dónde acaba su último trozo: un trozo largo da muchas ventanas, pero puede haber
        // otro más adelante con el mismo desplazamiento.
        std::map<std::pair<uint32_t, int64_t>, size_t> hasta;
        rh.recorre(d, [&](size_t p, uint64_t h) {
            if (anillo.size() == w) anillo.erase(anillo.begin());
            anillo.emplace_back(h, p);
            if (anillo.size() < w && p + k < d.size()) return;
            auto m = std::min_element(anillo.begin(), anillo.end(), [](auto& a, auto& b) { return a.first < b.first || (a.first == b.first && a.second > b.second); });
            if (m->second == elegido) return;
            elegido = m->second;
            if (relleno(d.data() + elegido, k)) return;
            auto it = std::lower_bound(indice.begin(), indice.end(), m->first, [](const Entrada& e, uint64_t h) { return e.h < h; });
            for (; it != indice.end() && it->h == m->first; ++it) {
                candidatos++;
                const uint32_t fi = it->f, fp = it->p;
                const std::vector<uint8_t>& q = pd[fi];
                const size_t gp = m->second;
                if (!std::equal(d.begin() + gp, d.begin() + gp + k, q.begin() + fp)) continue;   // colisión del hash
                size_t& fin = hasta[{fi, (int64_t)fp - (int64_t)gp}];
                if (gp < fin) continue;
                size_t a = 0, b = k;   // se alarga
                while (gp > a && fp > a && d[gp - a - 1] == q[fp - a - 1]) a++;
                while (gp + b < d.size() && fp + b < q.size() && d[gp + b] == q[fp + b]) b++;
                fin = gp + b;
                std::printf("%s\t%zu\t%s\t%zu\t%zu\t", ruta.c_str(), gp - a, paq[fi].c_str(), fp - a, a + b);
                for (size_t i = 0; i < std::min<size_t>(a + b, 64); i++) std::printf("%02x", d[gp - a + i]);
                std::printf("\n");
                trozos++;
            }
        });
    }
    std::fprintf(stderr, "huellas: %.1f MB del juego, %zu candidatos, %zu trozos comunes de %zu bytes o más\n", juego_bytes / 1048576.0,
                 candidatos, trozos, k);
    return 0;
}
