// test_bionic.cpp — valida libbionic recompilada (tarea 1 de M3) con las MISMAS sondas que se
// ejecutan en el teléfono: tools/libm/libm_probe.c (29 funciones de libm) y
// tools/libc/libc_probe.c (rand, qsort con empates, strto*). Las sondas se compilan como C con
// sus llamadas redirigidas a p_<función> (tools/libc/probe_redirect.h para libm,
// -DPROBE_EXTERNAL para libc) y aquí cada p_<función> llama a la función recompilada con un Ctx,
// siguiendo el ABI AArch64 (enteros en x0.., float/double en v0..).
//
// Uso: BIONIC_SO=build-comun/bionic/libbionic.so test_{libm,libc}_bionic DIR_SALIDA
#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

#include "rt_host.hpp"

// El runtime espera las tablas del juego; este banco no lo carga.
namespace rt {
extern const FnEntry g_fn_table[] = {{0, nullptr, nullptr}};
extern const size_t g_fn_count = 0;
extern const char* const g_import_names[] = {""};
extern const size_t g_import_count = 0;
}  // namespace rt

using rt::Ctx;

namespace {

Ctx* ctx() {
    static bool loaded = false;
    if (!loaded) {
        const char* so = std::getenv("BIONIC_SO");
        if (!so) { std::fprintf(stderr, "falta BIONIC_SO=ruta/libbionic.so\n"); std::exit(2); }
        rt::load_bionic(so);
        loaded = true;
    }
    return rt::thread_ctx();
}
uint64_t fn(const char* name) {
    uint64_t a = rt::bionic_addr(name);
    if (!a) { std::fprintf(stderr, "libbionic no define %s\n", name); std::abort(); }
    return a;
}
template <class T> void setv(Ctx* c, int i, T v) { rt::set_scalar<T>(c->vr[i], v); }
template <class T> T getv(Ctx* c) { return rt::lane<T>(c->vr[0], 0); }

// long double de AArch64 (binary128) -> long double del x86 (80 bits), conservando el
// redondeo: los bits que no caben se pliegan en un bit "sticky".
long double from_q(const rt::V128& q) {
    uint64_t lo, hi;
    std::memcpy(&lo, q.b, 8);
    std::memcpy(&hi, q.b + 8, 8);
    int sign = hi >> 63;
    int exp = (hi >> 48) & 0x7fff;
    uint64_t mhi = hi & 0xffffffffffffull;   // 48 bits altos de la mantisa (112 en total)
    long double r;
    if (exp == 0x7fff) r = (mhi | lo) ? NAN : INFINITY;
    else if (exp == 0 && !(mhi | lo)) r = 0.0L;
    else {
        // mantisa de 64 bits con el 1 implícito explícito: 1 + 63 bits de los 112
        uint64_t m = (exp ? 1ull << 63 : 0) | (mhi << 15) | (lo >> 49);
        if (lo & ((1ull << 49) - 1)) m |= 1;   // sticky
        r = std::ldexp((long double)m, (exp ? exp : 1) - 16383 - 63);
    }
    return sign ? -r : r;
}

// qsort de la sonda: el comparador es una función del anfitrión. Se le da un handle cuyo shim
// la llama con los dos punteros.
int (*g_cmp)(const void*, const void*);
void cmp_shim(Ctx* c) { c->x[0] = (uint32_t)g_cmp(reinterpret_cast<void*>(c->x[0]), reinterpret_cast<void*>(c->x[1])); }

}  // namespace

extern "C" {
// ---------------------------------------------------------------- libm
#define F1(n) float p_##n(float x) { Ctx* c = ctx(); setv(c, 0, x); rt::call_addr(c, fn(#n)); return getv<float>(c); }
#define D1(n) double p_##n(double x) { Ctx* c = ctx(); setv(c, 0, x); rt::call_addr(c, fn(#n)); return getv<double>(c); }
#define F2(n) float p_##n(float x, float y) { Ctx* c = ctx(); setv(c, 0, x); setv(c, 1, y); rt::call_addr(c, fn(#n)); return getv<float>(c); }
#define D2(n) double p_##n(double x, double y) { Ctx* c = ctx(); setv(c, 0, x); setv(c, 1, y); rt::call_addr(c, fn(#n)); return getv<double>(c); }
F1(sinf) F1(cosf) F1(tanf) F1(expf) F1(exp2f) F1(logf) F1(log2f) F1(log10f) F1(log1pf) F1(cbrtf) F1(asinf) F1(acosf) F1(atanf)
F1(tanhf) F1(coshf) D1(cos) D1(cosh) D1(sinh) D1(asinh) F2(atan2f) F2(powf) F2(fmodf) D2(pow)
long p_lroundf(float x) { Ctx* c = ctx(); setv(c, 0, x); return (long)rt::call_addr(c, fn("lroundf")); }
long long p_llrintf(float x) { Ctx* c = ctx(); setv(c, 0, x); return (long long)rt::call_addr(c, fn("llrintf")); }
void p_sincosf(float x, float* s, float* co) { Ctx* c = ctx(); setv(c, 0, x); rt::call(c, fn("sincosf"), s, co); }
void p_sincos(double x, double* s, double* co) { Ctx* c = ctx(); setv(c, 0, x); rt::call(c, fn("sincos"), s, co); }
float p_ldexpf(float x, int e) { Ctx* c = ctx(); setv(c, 0, x); rt::call(c, fn("ldexpf"), (int64_t)e); return getv<float>(c); }
double p_frexp(double x, int* e) { Ctx* c = ctx(); setv(c, 0, x); rt::call(c, fn("frexp"), e); return getv<double>(c); }

// ---------------------------------------------------------------- libc
int p_rand(void) { return (int)rt::call(ctx(), fn("rand")); }
void p_srand(unsigned s) { rt::call(ctx(), fn("srand"), (uint64_t)s); }
int p_rand_r(unsigned* s) { return (int)rt::call(ctx(), fn("rand_r"), s); }
void p_qsort(void* b, size_t n, size_t sz, int (*cmp)(const void*, const void*)) {
    static uint64_t h = rt::register_handle("probe_cmp", cmp_shim);
    g_cmp = cmp;
    rt::call(ctx(), fn("qsort"), b, n, sz, h);
}
float p_strtof(const char* s, char** e) { Ctx* c = ctx(); rt::call(c, fn("strtof"), s, e); return getv<float>(c); }
double p_strtod(const char* s, char** e) { Ctx* c = ctx(); rt::call(c, fn("strtod"), s, e); return getv<double>(c); }
long double p_strtold(const char* s, char** e) { Ctx* c = ctx(); rt::call(c, fn("strtold"), s, e); return from_q(c->vr[0]); }
long p_strtol(const char* s, char** e, int b) { return (long)rt::call(ctx(), fn("strtol"), s, e, (int64_t)b); }
long long p_strtoll(const char* s, char** e, int b) { return (long long)rt::call(ctx(), fn("strtoll"), s, e, (int64_t)b); }
unsigned long p_strtoul(const char* s, char** e, int b) { return rt::call(ctx(), fn("strtoul"), s, e, (int64_t)b); }
unsigned long long p_strtoull(const char* s, char** e, int b) { return rt::call(ctx(), fn("strtoull"), s, e, (int64_t)b); }
int p_atoi(const char* s) { return (int)rt::call(ctx(), fn("atoi"), s); }
long long p_atoll(const char* s) { return (long long)rt::call(ctx(), fn("atoll"), s); }
double p_wcstod(const wchar_t* s, wchar_t** e) { Ctx* c = ctx(); rt::call(c, fn("wcstod"), s, e); return getv<double>(c); }
float p_wcstof(const wchar_t* s, wchar_t** e) { Ctx* c = ctx(); rt::call(c, fn("wcstof"), s, e); return getv<float>(c); }
int* p_errno(void) { ctx(); return &errno; }   // el shim __errno de libbionic devuelve el errno del anfitrión
// No están en libbionic (decisión de la tarea 0): las del anfitrión.
int p_snprintf(char* b, size_t n, const char* f, ...) { va_list a; va_start(a, f); int r = std::vsnprintf(b, n, f, a); va_end(a); return r; }
int p_strcmp(const char* a, const char* b) { return std::strcmp(a, b); }
int p_strncmp(const char* a, const char* b, size_t n) { return std::strncmp(a, b, n); }
int p_memcmp(const void* a, const void* b, size_t n) { return std::memcmp(a, b, n); }
}
