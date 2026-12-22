// test_fuzz — banda "recompilado" del fuzz diferencial a 3 bandas (ver tools/py/fuzz.py).
//
// Lee vectors.bin (estados de entrada + salida del ARM en Unicorn), ejecuta cada caso
// recompilado (f_<id>) con la ventana de scratch mapeada en la MISMA dirección que en Unicorn y
// en el celular, compara con Unicorn y escribe su propia salida (FZR) para la comparación a
// 3 bandas (fuzz.py compare).
//
// Uso: test_fuzz vectors.bin salida_recomp.bin
#include <sys/mman.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "rt_host.hpp"

namespace rt {
struct FuzzFn { uint32_t id; GuestFn fn; };
extern const FuzzFn g_fuzz_table[];
extern const size_t g_fuzz_count;
}  // namespace rt

namespace {

#pragma pack(push, 1)
struct State {
    uint64_t x[31], sp;
    uint32_t nzcv, fpcr;
    uint8_t v[32][16];
};
struct Chunk { uint32_t idx; uint8_t b[16]; };
struct Rec {
    uint32_t fault, ndirty;   // fault: 0 ok, 1 excepción, 2 no ejecutado
    State st;
    Chunk ch[8];
};
struct Vec { uint32_t id, pad; State in; Rec unicorn; };
#pragma pack(pop)
static_assert(sizeof(State) == 776 && sizeof(Rec) == 944);

void to_ctx(const State& s, rt::Ctx& c) {
    std::memset(&c, 0, sizeof c);
    std::memcpy(c.x, s.x, sizeof c.x);
    c.sp = s.sp;
    rt::set_nzcv(&c, s.nzcv >> 28);
    for (int i = 0; i < 32; i++) std::memcpy(c.vr[i].b, s.v[i], 16);
}
void from_ctx(const rt::Ctx& c, State& s) {
    std::memset(&s, 0, sizeof s);
    std::memcpy(s.x, c.x, sizeof s.x);
    s.sp = c.sp;
    s.nzcv = rt::get_nzcv(&c) << 28;
    for (int i = 0; i < 32; i++) std::memcpy(s.v[i], c.vr[i].b, 16);
}

// "" si coincide; si no, la primera diferencia.
std::string diff(const Rec& w, const Rec& g) {
    char b[256];
    for (int i = 0; i < 31; i++)
        if (w.st.x[i] != g.st.x[i]) { std::snprintf(b, sizeof b, "x%d: esperado %016llx, obtenido %016llx", i, (unsigned long long)w.st.x[i], (unsigned long long)g.st.x[i]); return b; }
    if (w.st.sp != g.st.sp) return "sp";
    if (w.st.nzcv >> 28 != g.st.nzcv >> 28) { std::snprintf(b, sizeof b, "nzcv: esperado %x, obtenido %x", w.st.nzcv >> 28, g.st.nzcv >> 28); return b; }
    for (int i = 0; i < 32; i++)
        if (std::memcmp(w.st.v[i], g.st.v[i], 16)) {
            uint64_t a[2], c[2];
            std::memcpy(a, w.st.v[i], 16);
            std::memcpy(c, g.st.v[i], 16);
            std::snprintf(b, sizeof b, "v%d: esperado %016llx_%016llx, obtenido %016llx_%016llx", i, (unsigned long long)a[1], (unsigned long long)a[0],
                          (unsigned long long)c[1], (unsigned long long)c[0]);
            return b;
        }
    if (w.ndirty != g.ndirty || std::memcmp(w.ch, g.ch, sizeof(Chunk) * std::min(w.ndirty, 8u))) {
        std::snprintf(b, sizeof b, "ventana: esperados %u bloques modificados, obtenidos %u (o contenido distinto)", w.ndirty, g.ndirty);
        return b;
    }
    return "";
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) { std::fprintf(stderr, "uso: %s vectors.bin salida.bin\n", argv[0]); return 2; }
    rt::g_base = 0x40000000;   // = BASE de tools/py/oracle.py: adr/adrp dan lo mismo que en Unicorn
    std::map<uint32_t, rt::GuestFn> fns;
    for (size_t i = 0; i < rt::g_fuzz_count; i++) fns[rt::g_fuzz_table[i].id] = rt::g_fuzz_table[i].fn;

    std::ifstream f(argv[1], std::ios::binary);
    char magic[4];
    uint32_t n, wsize, pad;
    uint64_t win;
    f.read(magic, 4);
    f.read(reinterpret_cast<char*>(&n), 4);
    f.read(reinterpret_cast<char*>(&win), 8);
    f.read(reinterpret_cast<char*>(&wsize), 4);
    f.read(reinterpret_cast<char*>(&pad), 4);
    if (!f || std::memcmp(magic, "FZ2", 4)) { std::fprintf(stderr, "formato desconocido\n"); return 2; }
    std::vector<uint8_t> init(wsize);
    f.read(reinterpret_cast<char*>(init.data()), wsize);
    // Ventana de scratch en la misma dirección que en Unicorn y en el celular.
    void* w = mmap(reinterpret_cast<void*>(win), wsize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (w != reinterpret_cast<void*>(win)) { std::perror("mmap ventana"); return 2; }
    uint8_t* W = static_cast<uint8_t*>(w);

    std::ofstream out(argv[2], std::ios::binary);
    out.write("FZR", 4);
    out.write(reinterpret_cast<char*>(&n), 4);
    std::map<uint32_t, std::string> first_fail;
    int pass = 0, fail = 0, skipped = 0;
    for (uint32_t k = 0; k < n; k++) {
        Vec v;
        f.read(reinterpret_cast<char*>(&v), sizeof v);
        Rec r{};
        auto it = fns.find(v.id);
        // Lo que falla en Unicorn (acceso fuera de la ventana, alineación...) no se puede
        // ejecutar aquí: el recompilado no modela excepciones del ARM.
        if (it == fns.end() || v.unicorn.fault) {
            r.fault = 2;
            skipped++;
            out.write(reinterpret_cast<char*>(&r), sizeof r);
            continue;
        }
        std::memcpy(W, init.data(), wsize);
        rt::Ctx c;
        to_ctx(v.in, c);
        it->second(&c);
        from_ctx(c, r.st);
        for (uint32_t i = 0; i < wsize; i += 16)
            if (std::memcmp(W + i, init.data() + i, 16)) {
                if (r.ndirty < 8) { r.ch[r.ndirty].idx = i / 16; std::memcpy(r.ch[r.ndirty].b, W + i, 16); }
                r.ndirty++;
            }
        out.write(reinterpret_cast<char*>(&r), sizeof r);
        std::string d = diff(v.unicorn, r);
        if (d.empty()) { pass++; continue; }
        fail++;
        first_fail.try_emplace(v.id, d);
    }
    for (auto& [id, d] : first_fail) std::printf("FALLA caso %u: %s\n", id, d.c_str());
    std::printf("\nresumen recompilado vs Unicorn: %d casos OK, %d fallidos (%zu códigos), %d no ejecutables (excepción en Unicorn)\n", pass, fail,
                first_fail.size(), skipped);
    return fail ? 1 : 0;
}
