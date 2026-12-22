// test_init — ejecuta los constructores (DT_INIT_ARRAY) del .so recompilado completo (tarea 7)
// en el modo "disposición del oráculo" y vuelca la memoria para compararla con tools/py/init_compare.py,
// que hace lo mismo en Unicorn con la MISMA base (0x40000000).
//
// Volcado (formato "PBM1", lo lee init_compare.py):
//   "PBM1" u64 inicio u64 longitud  bytes[longitud]        (segmento RW: .data.rel.ro ... fin de .bss)
//   u32 n  n x (u64 fn, u64 arg, u64 dso)                   (lo registrado con __cxa_atexit, en orden)
//   u32 m  m x (u64 dirección relativa, u32 tamaño)         (M3: mutex/cond/rwlock en formato glibc)
//
// Con JNI.txt (tarea 8), después de los constructores llama a JNI_OnLoad(vm, NULL) con el
// JavaVM falso de runtime/jni.cpp, el volcado es el de DESPUÉS de JNI_OnLoad, y en JNI.txt se
// escriben las llamadas JNI (una por línea) y la tabla de nativos registrados (TSV).
//
// Uso: test_init libpayback3.so SALIDA.bin [JNI.txt]
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>

#include "elf_image.hpp"
#include "rt_host.hpp"

namespace rt { Shim find_libc_host_shim(const std::string& n); bool funopen_stdio(Ctx* c, const char* name, uint64_t file); }

// Los FILE de funopen (assets) contra glibc sobre los mismos datos. El caso que falló en M5: fseek(SEEK_CUR)
// con bytes ya leídos en el búfer (la radio abierta a mitad de pista sonaba a ruido).
static std::string g_blob;
static int64_t g_at;
static bool check_funopen(rt::Ctx* c) {
    for (int i = 0; i < 20000; i++) g_blob += (char)(i * 7 + i / 256);
    uint64_t rd = rt::register_handle("test_read", [](rt::Ctx* c) {
        int64_t n = std::min<int64_t>((int32_t)c->x[2], (int64_t)g_blob.size() - g_at);
        std::memcpy(reinterpret_cast<void*>(c->x[1]), g_blob.data() + g_at, (size_t)n);
        g_at += n, c->x[0] = (uint64_t)n;
    });
    uint64_t sk = rt::register_handle("test_seek", [](rt::Ctx* c) {
        int64_t to = (int64_t)c->x[1] + ((int)c->x[2] == SEEK_CUR ? g_at : (int)c->x[2] == SEEK_END ? (int64_t)g_blob.size() : 0);
        if (to < 0) { c->x[0] = (uint64_t)-1; return; }
        g_at = to, c->x[0] = (uint64_t)to;
    });
    auto fn = [&](const char* name, uint64_t a, uint64_t b, uint64_t d, uint64_t e) {
        c->x[0] = a, c->x[1] = b, c->x[2] = d, c->x[3] = e, c->x[4] = 0;
        rt::find_libc_host_shim(name)(c);
        return c->x[0];
    };
    uint64_t f = fn("funopen", 1, rd, 0, sk);
    FILE* h = fmemopen(g_blob.data(), g_blob.size(), "rb");
    struct { char op; int64_t n; int whence; } steps[] = {{'r', 24, 0}, {'r', 1, 0}, {'s', 3000, SEEK_CUR}, {'r', 100, 0}, {'r', 5000, 0}, {'s', -50, SEEK_CUR},
                                                           {'r', 10, 0}, {'s', 0, SEEK_END}, {'s', 700, SEEK_SET}, {'r', 1500, 0}, {'s', 0, SEEK_CUR}, {'r', 3, 0}};
    bool ok = true;
    for (auto& s : steps) {
        char a[8192] = {}, b[8192] = {};
        if (s.op == 'r') ok &= fn("fread", reinterpret_cast<uint64_t>(a), 1, (uint64_t)s.n, f) == std::fread(b, 1, (size_t)s.n, h) && !std::memcmp(a, b, sizeof a);
        else ok &= (int)fn("fseek", f, (uint64_t)s.n, (uint64_t)s.whence, 0) == std::fseek(h, s.n, s.whence);
        ok &= (int64_t)fn("ftell", f, 0, 0, 0) == std::ftell(h);
    }
    std::fclose(h);
    // Escritura, con un destino que acepta 700 bytes por llamada y falla al pasar de 5000 (así se guardan las partidas).
    static std::string out;
    uint64_t wr = rt::register_handle("test_write", [](rt::Ctx* c) {
        int64_t n = std::min<int64_t>((int32_t)c->x[2], 700);
        if (out.size() >= 5000) { c->x[0] = (uint32_t)-1; return; }
        out.append(reinterpret_cast<const char*>(c->x[1]), (size_t)n), c->x[0] = (uint64_t)n;
    });
    uint64_t w = fn("funopen", 1, 0, wr, 0), src = reinterpret_cast<uint64_t>(g_blob.data());
    auto put = [&](uint64_t size, uint64_t n) { c->x[0] = src, c->x[1] = size, c->x[2] = n, c->x[3] = w; return rt::funopen_stdio(c, "fwrite", w) ? c->x[0] : ~0ull; };
    ok &= put(1500, 2) == 2 && out == g_blob.substr(0, 3000) && fn("ferror", w, 0, 0, 0) == 0;
    ok &= put(1000, 4) < 4 && fn("ferror", w, 0, 0, 0) != 0 && fn("fclose", w, 0, 0, 0) == 0;
    std::printf("funopen: %s\n", ok ? "igual que glibc" : "DIFERENTE de glibc");
    return ok;
}

template <class T> static void put(std::ofstream& f, T v) { f.write(reinterpret_cast<const char*>(&v), sizeof v); }

int main(int argc, char** argv) {
    if (argc != 3 && argc != 4) { std::fprintf(stderr, "uso: %s SO SALIDA.bin [JNI.txt]\n", argv[0]); return 2; }
    elfimg::Image img(argv[1]);
    rt::g_oracle_layout = true;
    rt::check_target(argv[1]);
    rt::load_image(argv[1], rt::kOracleBase);
    rt::Ctx* c = rt::thread_ctx();

    // Constructores en orden, como el linker de bionic (call_array: de 0 a n-1).
    uint64_t arr = img.dyn(DT_INIT_ARRAY), n = img.dyn(DT_INIT_ARRAYSZ) / 8;
    for (uint64_t i = 0; i < n; i++) {
        uint64_t fn = rt::ld<uint64_t>(rt::g_base + arr + 8 * i);   // ya reubicado: dirección absoluta
        std::printf("init_array[%llu] = %s\n", (unsigned long long)i, rt::guest_symbol(fn).c_str());
        rt::call(c, fn);
    }

    if (argc == 4) {
        uint64_t vm = rt::jni_vm();
        uint64_t r = rt::call(c, rt::g_base + rt::export_addr("JNI_OnLoad"), vm, 0);
        std::ofstream j(argv[3]);
        j << "JNI_OnLoad = 0x" << std::hex << (uint32_t)r << std::dec << "\n## llamadas\n";
        for (auto& l : rt::jni_log()) j << l << "\n";
        j << "## nativos\nclase\tnombre\tfirma\tdirección\tfunción recompilada\n";
        for (auto& n : rt::jni_natives())
            j << n.cls << "\t" << n.name << "\t" << n.sig << "\t" << rt::guest_symbol(n.fn) << "\n";
        std::printf("JNI_OnLoad devolvió 0x%x; %zu llamadas JNI, %zu nativos registrados -> %s\n", (uint32_t)r, rt::jni_log().size(),
                    rt::jni_natives().size(), argv[3]);
    }

    const elfimg::Section* lo = img.section(".data.rel.ro");
    const elfimg::Section* hi = img.section(".bss");
    uint64_t start = lo->addr, len = hi->addr + hi->size - lo->addr;
    std::ofstream f(argv[2], std::ios::binary);
    f.write("PBM1", 4);
    put<uint64_t>(f, start);
    put<uint64_t>(f, len);
    f.write(reinterpret_cast<const char*>(rt::g_base + start), (std::streamsize)len);
    const auto& ax = rt::atexit_list();
    put<uint32_t>(f, (uint32_t)ax.size());
    for (auto& e : ax) put(f, e.fn), put(f, e.arg), put(f, e.dso);
    // M3: objetos de sincronización en formato glibc (dirección relativa, tamaño) para enmascarar.
    std::vector<std::pair<uint64_t, uint32_t>> sy;
    for (auto& [a, n] : rt::sync_objects())
        if (a >= rt::g_base + start && a < rt::g_base + start + len) sy.push_back({a - rt::g_base, n});
    put<uint32_t>(f, (uint32_t)sy.size());
    for (auto& [a, n] : sy) put(f, a), put(f, n);
    std::printf("%llu constructores ejecutados; %zu destructores registrados con __cxa_atexit; volcado de %llu bytes en %s\n",
                (unsigned long long)n, ax.size(), (unsigned long long)len, argv[2]);
    return check_funopen(c) ? 0 : 1;
}
