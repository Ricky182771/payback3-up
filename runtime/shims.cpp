// shims.cpp — implementación de los imports (libc/libm de bionic) sobre la libc del host.
//
// Cada shim recibe el Ctx y sigue el ABI AArch64:
//   enteros/punteros: x0..x7 (resultado en x0);  float/double: v0..v7 (resultado en v0).
// Como la memoria invitada es memoria del host, los punteros se pasan tal cual.
#include <malloc.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <cerrno>
#include <mutex>
#include <string>
#include <unordered_map>

#include "guest_args.hpp"
#include "rt_host.hpp"

namespace rt {

// __stack_chk_guard: el código lo lee por GOT y también desde TLS slot 5. Valor fijo y
// determinista (el mismo en el oráculo Unicorn) para que las ejecuciones sean comparables.
uint64_t g_stack_guard = 0x5a5aa5a5c3c33c3cull;

namespace {
}  // namespace
FILE* host_file(uint64_t f);
bool funopen_stdio(Ctx* c, const char* name, uint64_t file);   // libc_host.cpp
namespace {

// ---------------------------------------------------------------- FILE de bionic
// __sF es un array de 3 FILE de bionic (sizeof(FILE) = 152 en 64 bits). stdout/stderr
// son variables que apuntan a __sF[1] y __sF[2]. Solo se usan como "identidad".
alignas(16) uint8_t g_sF[3 * 152];
uint64_t g_stdin_var = reinterpret_cast<uint64_t>(&g_sF[0]);
uint64_t g_stdout_var = reinterpret_cast<uint64_t>(&g_sF[152]);
uint64_t g_stderr_var = reinterpret_cast<uint64_t>(&g_sF[304]);
// SL_IID_*: OpenSL ES usa la DIRECCIÓN de estos objetos como identificador de interfaz.
// SL_IID_*: cada variable apunta a su SLInterfaceID (16 bytes; el contenido da igual, el OpenSL
// falso compara el puntero). Orden: ENGINE, ANDROIDSIMPLEBUFFERQUEUE, ANDROIDCONFIGURATION, PLAY.
uint8_t g_sl_iid_data[4][16] = {{1}, {2}, {3}, {4}};
uint64_t g_sl_iid[4] = {reinterpret_cast<uint64_t>(g_sl_iid_data[0]), reinterpret_cast<uint64_t>(g_sl_iid_data[1]),
                        reinterpret_cast<uint64_t>(g_sl_iid_data[2]), reinterpret_cast<uint64_t>(g_sl_iid_data[3])};


// ---------------------------------------------------------------- argumentos
uint64_t X(Ctx* c, int i) { return c->x[i]; }
template <class T> T* P(Ctx* c, int i) { return reinterpret_cast<T*>(c->x[i]); }
double D(Ctx* c, int i) { return lane<double>(c->vr[i], 0); }
float F(Ctx* c, int i) { return lane<float>(c->vr[i], 0); }
void ret(Ctx* c, uint64_t v) { c->x[0] = v; }
void retp(Ctx* c, const void* p) { c->x[0] = reinterpret_cast<uint64_t>(p); }
void retd(Ctx* c, double v) { set_scalar<double>(c->vr[0], v); }
void retf(Ctx* c, float v) { set_scalar<float>(c->vr[0], v); }

// ---------------------------------------------------------------- shims
#define SH(name) void sh_##name(Ctx* c)

// Heap: el del host, o en modo oráculo un "bump allocator" idéntico a oracle.alloc (mismas
// direcciones, alineación 16, sin reutilizar; empieza a cero porque es un mmap nuevo).
std::mutex g_bump_mu;
uint64_t g_bump_top = 0;
std::unordered_map<uint64_t, uint64_t> g_bump_size;
void* bump(uint64_t n, uint64_t align = 16) {
    std::lock_guard<std::mutex> l(g_bump_mu);
    if (!g_bump_top) {
        void* p = mmap(reinterpret_cast<void*>(kOracleHeap), kOracleHeapSize, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0);
        if (p != reinterpret_cast<void*>(kOracleHeap)) { std::perror("rt: mmap heap oráculo"); std::abort(); }
        g_bump_top = kOracleHeap;
    }
    uint64_t a = (g_bump_top + align - 1) & ~(align - 1);
    g_bump_top = a + std::max<uint64_t>(n, 1);
    if (g_bump_top > kOracleHeap + kOracleHeapSize) { std::fprintf(stderr, "rt: heap del modo oráculo agotado\n"); std::abort(); }
    g_bump_size[a] = n;
    return reinterpret_cast<void*>(a);
}
SH(malloc) { retp(c, g_oracle_layout ? bump(X(c, 0)) : std::malloc(X(c, 0))); }
SH(free) {
#ifdef _WIN32
    if (!g_oracle_layout) win_free(P<void>(c, 0));
#else
    if (!g_oracle_layout) std::free(P<void>(c, 0));
#endif
}
SH(calloc) { retp(c, g_oracle_layout ? bump(X(c, 0) * X(c, 1)) : std::calloc(X(c, 0), X(c, 1))); }
SH(realloc) {
    if (!g_oracle_layout) { retp(c, std::realloc(P<void>(c, 0), X(c, 1))); return; }
    void* r = bump(X(c, 1));
    if (X(c, 0)) {
        uint64_t old;
        { std::lock_guard<std::mutex> l(g_bump_mu); old = g_bump_size.at(X(c, 0)); }
        std::memcpy(r, P<void>(c, 0), std::min(old, X(c, 1)));
    }
    retp(c, r);
}
SH(memalign) {
    if (g_oracle_layout) { retp(c, bump(X(c, 1), std::max<uint64_t>(X(c, 0), 16))); return; }
#ifdef _WIN32
    retp(c, win_aligned_alloc(X(c, 0), X(c, 1)));
#else
    retp(c, std::aligned_alloc(X(c, 0), (X(c, 1) + X(c, 0) - 1) / X(c, 0) * X(c, 0)));
#endif
}
SH(posix_memalign) {
    if (g_oracle_layout) { *P<void*>(c, 0) = bump(X(c, 2), std::max<uint64_t>(X(c, 1), 16)); ret(c, 0); return; }
    ret(c, (uint32_t)::posix_memalign(P<void*>(c, 0), X(c, 1), X(c, 2)));
}
SH(memcpy) { std::memcpy(P<void>(c, 0), P<void>(c, 1), X(c, 2)); }
SH(memmove) { std::memmove(P<void>(c, 0), P<void>(c, 1), X(c, 2)); }
SH(memset) { std::memset(P<void>(c, 0), (int)X(c, 1), X(c, 2)); }
SH(memcmp) { ret(c, (uint32_t)std::memcmp(P<void>(c, 0), P<void>(c, 1), X(c, 2))); }
SH(memchr) { retp(c, std::memchr(P<void>(c, 0), (int)X(c, 1), X(c, 2))); }
SH(strlen) { ret(c, std::strlen(P<char>(c, 0))); }
SH(strcmp) { ret(c, (uint32_t)std::strcmp(P<char>(c, 0), P<char>(c, 1))); }
SH(strncmp) { ret(c, (uint32_t)std::strncmp(P<char>(c, 0), P<char>(c, 1), X(c, 2))); }
SH(strcpy) { retp(c, std::strcpy(P<char>(c, 0), P<char>(c, 1))); }
SH(strncpy) { retp(c, std::strncpy(P<char>(c, 0), P<char>(c, 1), X(c, 2))); }
SH(strchr) { retp(c, std::strchr(P<char>(c, 0), (int)X(c, 1))); }
SH(strrchr) { retp(c, std::strrchr(P<char>(c, 0), (int)X(c, 1))); }
SH(strstr) { retp(c, std::strstr(P<char>(c, 0), P<char>(c, 1))); }
SH(strdup) { retp(c, ::strdup(P<char>(c, 0))); }
// Para libbionic (y el juego): errno del anfitrión (mismos valores en Linux arm64 y x86-64),
// new[]/delete[] sobre el heap de los shims y clasificación de caracteres anchos (wchar_t es
// de 4 bytes en las dos plataformas).
SH(__errno) { retp(c, &errno); }
SH(_Znam) { sh_malloc(c); }
SH(_ZdaPv) { sh_free(c); }
SH(iswspace) { ret(c, (uint32_t)::iswspace((wint_t)X(c, 0))); }
SH(iswalnum) { ret(c, (uint32_t)::iswalnum((wint_t)X(c, 0))); }
SH(iswdigit) { ret(c, (uint32_t)::iswdigit((wint_t)X(c, 0))); }
SH(iswxdigit) { ret(c, (uint32_t)::iswxdigit((wint_t)X(c, 0))); }
SH(wcsspn) { ret(c, std::wcsspn(P<wchar_t>(c, 0), P<wchar_t>(c, 1))); }
SH(abort) { std::fprintf(stderr, "rt: el código invitado llamó a abort() (x30=0x%llx)\n", (unsigned long long)(c->x[30] - g_base)); std::abort(); }
SH(__stack_chk_fail) { std::fprintf(stderr, "rt: __stack_chk_fail (canario de pila corrupto), x30=0x%llx\n", (unsigned long long)(c->x[30] - g_base)); std::abort(); }
// libm: se usa la del host (glibc). OJO: puede diferir de bionic en el último bit (ver informe).
SH(cos) { retd(c, std::cos(D(c, 0))); }
SH(sin) { retd(c, std::sin(D(c, 0))); }
SH(tan) { retd(c, std::tan(D(c, 0))); }
SH(acos) { retd(c, std::acos(D(c, 0))); }
SH(asin) { retd(c, std::asin(D(c, 0))); }
SH(atan) { retd(c, std::atan(D(c, 0))); }
SH(atan2) { retd(c, std::atan2(D(c, 0), D(c, 1))); }
SH(exp) { retd(c, std::exp(D(c, 0))); }
SH(log) { retd(c, std::log(D(c, 0))); }
SH(log10) { retd(c, std::log10(D(c, 0))); }
SH(pow) { retd(c, std::pow(D(c, 0), D(c, 1))); }
SH(sqrt) { retd(c, std::sqrt(D(c, 0))); }
SH(fmod) { retd(c, std::fmod(D(c, 0), D(c, 1))); }
SH(floor) { retd(c, std::floor(D(c, 0))); }
SH(ceil) { retd(c, std::ceil(D(c, 0))); }
SH(cosf) { retf(c, std::cos(F(c, 0))); }
SH(sinf) { retf(c, std::sin(F(c, 0))); }
SH(tanf) { retf(c, std::tan(F(c, 0))); }
SH(acosf) { retf(c, std::acos(F(c, 0))); }
SH(asinf) { retf(c, std::asin(F(c, 0))); }
SH(atanf) { retf(c, std::atan(F(c, 0))); }
SH(atan2f) { retf(c, std::atan2(F(c, 0), F(c, 1))); }
SH(expf) { retf(c, std::exp(F(c, 0))); }
SH(logf) { retf(c, std::log(F(c, 0))); }
SH(powf) { retf(c, std::pow(F(c, 0), F(c, 1))); }
SH(fmodf) { retf(c, std::fmod(F(c, 0), F(c, 1))); }
SH(sqrtf) { retf(c, std::sqrt(F(c, 0))); }
// sistema
// getauxval: lo que da el Galaxy A15 (mismos valores que AUXV en oracle.py). El código de
// detección de CPU del .so (outline atomics, etc.) guarda el resultado en .bss.
SH(getauxval) { uint64_t t = X(c, 0); ret(c, t == 16 ? 0x119FFF : 0); }   // AT_HWCAP del A15 (medido en M3); AT_HWCAP2 (26) = 0
SH(syscall) {
    if (X(c, 0) == 178) { ret(c, g_oracle_layout ? 1000 : (uint64_t)gettid()); return; }   // __NR_gettid (arm64)
    std::fprintf(stderr, "rt: syscall %llu sin implementar\n", (unsigned long long)X(c, 0));
    std::abort();
}
// stdio
SH(fprintf) { if (funopen_stdio(c, "fprintf", X(c, 0))) return; std::string s = guest_format(P<char>(c, 1), VarArgs::from_regs(c, 2)); std::fputs(s.c_str(), host_file(X(c, 0))); ret(c, s.size()); }
SH(printf) { std::string s = guest_format(P<char>(c, 0), VarArgs::from_regs(c, 1)); std::fputs(s.c_str(), stdout); ret(c, s.size()); }
SH(snprintf) {
    std::string s = guest_format(P<char>(c, 2), VarArgs::from_regs(c, 3));
    size_t n = X(c, 1);
    if (n) { size_t k = std::min(n - 1, s.size()); std::memcpy(P<char>(c, 0), s.data(), k); P<char>(c, 0)[k] = 0; }
    ret(c, s.size());
}
SH(sprintf) { std::string s = guest_format(P<char>(c, 1), VarArgs::from_regs(c, 2)); std::memcpy(P<char>(c, 0), s.c_str(), s.size() + 1); ret(c, s.size()); }
// shortcut: todos los destinos son punteros y hasta 8; con %Lf (long double de 128 bits) no vale. La 3.0.4 solo lee "MemTotal: %d".
SH(sscanf) {
    VarArgs va = VarArgs::from_regs(c, 2);
    void* p[8];
    for (auto& q : p) q = reinterpret_cast<void*>(va.next_int());
    ret(c, (uint32_t)std::sscanf(P<char>(c, 0), P<char>(c, 1), p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]));
}
// La 3.0.4 llama a mallopt(M_PURGE) cuando falla una asignación de Vulkan. bionic devuelve 1 si lo hizo.
SH(mallopt) {
    const bool purge = (int32_t)X(c, 0) == -101 || (int32_t)X(c, 0) == -104;   // M_PURGE, M_PURGE_ALL
#ifndef _WIN32
    if (purge) malloc_trim(0);
#endif
    ret(c, purge);
}
SH(__android_log_print) { std::string s = guest_format(P<char>(c, 2), VarArgs::from_regs(c, 3)); std::fprintf(stderr, "[log %d %s] %s\n", (int)X(c, 0), P<char>(c, 1), s.c_str()); ret(c, 1); }
SH(puts) { ret(c, (uint32_t)std::puts(P<char>(c, 0))); }
SH(fputs) { if (funopen_stdio(c, "fputs", X(c, 1))) return; ret(c, (uint32_t)std::fputs(P<char>(c, 0), host_file(X(c, 1)))); }
SH(fwrite) { if (funopen_stdio(c, "fwrite", X(c, 3))) return; ret(c, std::fwrite(P<void>(c, 0), X(c, 1), X(c, 2), host_file(X(c, 3)))); }
SH(fflush) { if (funopen_stdio(c, "fflush", X(c, 0))) return; ret(c, (uint32_t)std::fflush(X(c, 0) ? host_file(X(c, 0)) : nullptr)); }

#undef SH

}  // namespace

Shim find_thread_shim(const std::string& name);   // threads.cpp
Shim find_sync_shim(const std::string& name);     // sync.cpp

// FILE* del invitado -> FILE* del anfitrión (lo usa también libc_host.cpp).
FILE* host_file(uint64_t f) {
    uint64_t s = reinterpret_cast<uint64_t>(g_sF);
    if (f == s) return stdin;
    if (f == s + 152) return stdout;
    if (f == s + 304) return stderr;
    return reinterpret_cast<FILE*>(f);   // FILE* devuelto por un shim (fopen del host)
}

Shim find_libc_host_shim(const std::string& name);   // libc_host.cpp
namespace android { Shim find_android_shim(const std::string& name); }   // android/android.cpp

Shim find_shim(const std::string& name) {
    // Primero las APIs falsas compartidas con el oráculo del teléfono (Android, JNI, Vulkan,
    // red sin conexión, propiedades...): así las dos bandas ven exactamente lo mismo.
    if (Shim s = android::find_android_shim(name)) return s;
#define E(n) {#n, sh_##n}
    static const std::unordered_map<std::string, Shim> table = {
        E(malloc), E(free), E(calloc), E(realloc), E(memalign), E(posix_memalign), E(memcpy), E(memmove), E(memset), E(memcmp),
        E(memchr), E(strlen), E(strcmp), E(strncmp), E(strcpy), E(strncpy), E(strchr), E(strrchr), E(strstr), E(strdup), E(abort),
        E(__stack_chk_fail), E(cos), E(sin), E(tan), E(acos), E(asin), E(atan), E(atan2), E(exp), E(log), E(log10), E(pow), E(sqrt),
        E(fmod), E(floor), E(ceil), E(cosf), E(sinf), E(tanf), E(acosf), E(asinf), E(atanf), E(atan2f), E(expf), E(logf), E(powf),
        E(fmodf), E(sqrtf), E(fprintf), E(printf), E(snprintf), E(sprintf), E(__android_log_print), E(puts), E(fputs), E(fwrite),
        E(fflush), E(sscanf), E(mallopt), E(getauxval), E(syscall),
        E(__errno), E(_Znam), E(_ZdaPv), E(iswspace),
        E(iswalnum), E(iswdigit), E(iswxdigit), E(wcsspn),
    };
#undef E
    auto it = table.find(name);
    if (it != table.end()) return it->second;
    if (Shim s = find_sync_shim(name)) return s;
    if (Shim s = find_thread_shim(name)) return s;
    return find_libc_host_shim(name);
}

void* find_data_import(const std::string& name) {
    if (name == "__stack_chk_guard") return &g_stack_guard;
    if (name == "__sF") return g_sF;
    if (name == "stdin") return &g_stdin_var;
    if (name == "stdout") return &g_stdout_var;
    if (name == "stderr") return &g_stderr_var;
    if (name == "SL_IID_ENGINE") return &g_sl_iid[0];
    if (name == "SL_IID_ANDROIDSIMPLEBUFFERQUEUE") return &g_sl_iid[1];
    if (name == "SL_IID_ANDROIDCONFIGURATION") return &g_sl_iid[2];
    if (name == "SL_IID_PLAY") return &g_sl_iid[3];
    return nullptr;
}

}  // namespace rt
