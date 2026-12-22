// recomp_rt.hpp — lo que necesita el código C++ generado por tools/recomp.
//
// Modelo de ejecución:
//   * El estado de la CPU AArch64 invitada vive en un struct Ctx (registros, flags, NEON).
//   * Cada función del .so se traduce a `void g_<dirección>(rt::Ctx* c)`.
//   * Los argumentos y retornos siguen el ABI AArch64 dentro de Ctx (x0..x7, v0..v7).
//   * La memoria del invitado ES memoria del host: un puntero guest es un puntero host.
//     Por eso las cargas/almacenes son accesos directos (con memcpy para no depender
//     de la alineación).
//   * g_base es la dirección donde el runtime mapeó el .so (el código es PIC).
#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

namespace rt {

// Registro NEON de 128 bits. Se accede por "lanes" con lane<T>() / set_lane<T>().
struct alignas(16) V128 {
    uint8_t b[16];
};

struct Ctx {
    uint64_t x[31];      // x0..x30 (x29 = frame pointer, x30 = link register)
    uint64_t sp;
    uint64_t pc;         // solo se usa para pasar el destino a dispatch()
    uint8_t n, z, c, v;  // flags NZCV (0/1)
    V128 vr[32];         // v0..v31
    uint64_t fpcr, fpsr;
    uint64_t tpidr_el0;  // puntero al bloque TLS estilo bionic (canario en +0x28)
    // Monitor exclusivo para LDXR/STXR: se emula con compare-and-swap.
    uint64_t excl_addr, excl_val;
    int excl_size;       // 0 = sin reserva
    // Función con varias entradas (saltos al medio de otra): qué entrada usar (0 = la normal).
    // Lo fija el envoltorio g_<entrada> justo antes de saltar al cuerpo compartido.
    uint32_t entry;
    // Pila del invitado de este hilo [stack_lo, stack_hi): para recorrer la cadena de x29 en
    // los backtraces (rt::guest_backtrace) sin salirse de ella.
    uint64_t stack_lo, stack_hi;
};

using GuestFn = void (*)(Ctx*);

extern uint64_t g_base;                      // base de carga del .so
void dispatch(Ctx* c);                       // salta a c->pc (blr/br sin destino conocido)
void call_import(Ctx* c, uint32_t idx);      // llama al shim del import idx (ver tabla generada)
[[noreturn]] void trap(Ctx* c, uint64_t guest_addr, const char* what);

// ---------------------------------------------------------------- memoria
// Modos de acceso (los elige el recompilador con --mem=...):
//   M_PLAIN    memcpy: lo más rápido, pero para el compilador es memoria normal. Un "ldr" que en
//              el ARM era un load atómico relaxed (spin-wait sobre un flag que escribe otro hilo)
//              es una carrera de datos = UB: clang puede sacarlo del bucle y colgar el hilo.
//   M_VOLATILE acceso volatile (no se elimina ni se saca de bucles). En la práctica funciona,
//              pero en C++ una carrera sobre volatile sigue siendo UB.
//   M_RELAXED  atómicos relaxed (__atomic_*): definido en C++ aunque haya carreras. Es el modo
//              seguro y el que usa el build completo por defecto.
// Alineación: el ARM permite ldr/str desalineados (Linux/Android: SCTLR.A = 0) y entonces solo
// garantiza atomicidad byte a byte. En M_RELAXED, un acceso desalineado se hace sin UB:
//   * load: las 1 o 2 palabras alineadas de 8 bytes que lo contienen, con loads atómicos, y se
//     extraen los bytes (nunca cruzan página: no puede fallar donde el ARM no fallaría);
//   * store: un único store volatile desalineado (M4 0b; antes byte a byte). Atomicidad por byte,
//     como el ARM.
enum : int { M_PLAIN = 0, M_VOLATILE = 1, M_RELAXED = 2 };

template <class T> struct [[gnu::packed, gnu::may_alias]] Unaligned { T v; };

template <class T, int M = M_PLAIN> inline T ld(uint64_t a) {
    if constexpr (M == M_PLAIN) {
        T v;
        std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v);
        return v;
    } else if constexpr (M == M_VOLATILE) {
        return reinterpret_cast<const volatile Unaligned<T>*>(a)->v;
    } else {
        if ((a & (sizeof(T) - 1)) == 0) [[likely]]
            return __atomic_load_n(reinterpret_cast<const T*>(a), __ATOMIC_RELAXED);
        uint64_t lo = a & ~7ull, sh = (a & 7) * 8;
        unsigned __int128 w = __atomic_load_n(reinterpret_cast<const uint64_t*>(lo), __ATOMIC_RELAXED);
        if ((a & 7) + sizeof(T) > 8) w |= (unsigned __int128)__atomic_load_n(reinterpret_cast<const uint64_t*>(lo + 8), __ATOMIC_RELAXED) << 64;
        return (T)(w >> sh);
    }
}
template <class T, int M = M_PLAIN> inline void st(uint64_t a, T v) {
    if constexpr (M == M_PLAIN) {
        std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v);
    } else if constexpr (M == M_VOLATILE) {
        reinterpret_cast<volatile Unaligned<T>*>(a)->v = v;
    } else {
        if ((a & (sizeof(T) - 1)) == 0) [[likely]] {
            __atomic_store_n(reinterpret_cast<T*>(a), v, __ATOMIC_RELAXED);
            return;
        }
        // Desalineado (M4 0b): un único store volatile desalineado. El ARM tampoco lo hace
        // atómico (solo garantiza cada byte), y en x86 un mov desalineado nunca rompe un byte.
        reinterpret_cast<volatile Unaligned<T>*>(a)->v = v;
    }
}
// Bloques de n bytes (n múltiplo de 8: registros q, ld1/st1 de varios registros). El ARM solo
// garantiza atomicidad por elemento (<= 8 bytes), así que se copian palabras de 8 bytes.
template <int M = M_PLAIN> inline void ldblk(uint8_t* dst, uint64_t a, int n) {
    if constexpr (M == M_PLAIN) std::memcpy(dst, reinterpret_cast<const void*>(a), n);
    else for (int i = 0; i < n; i += 8) { uint64_t w = ld<uint64_t, M>(a + i); std::memcpy(dst + i, &w, 8); }
}
template <int M = M_PLAIN> inline void stblk(uint64_t a, const uint8_t* src, int n) {
    if constexpr (M == M_PLAIN) std::memcpy(reinterpret_cast<void*>(a), src, n);
    else for (int i = 0; i < n; i += 8) { uint64_t w; std::memcpy(&w, src + i, 8); st<uint64_t, M>(a + i, w); }
}

// Saturación a T del valor ancho W (definida más abajo, junto a los helpers enteros).
template <class T, class W> inline T sat(W v);

// ---------------------------------------------------------------- lanes NEON
template <class T> inline T lane(const V128& r, int i) { T v; std::memcpy(&v, r.b + i * sizeof(T), sizeof v); return v; }
template <class T> inline void set_lane(V128& r, int i, T v) { std::memcpy(r.b + i * sizeof(T), &v, sizeof v); }
inline V128 vzero() { V128 r; std::memset(r.b, 0, 16); return r; }
// Escribir un registro escalar FP/SIMD (b/h/s/d) pone a cero el resto de los 128 bits.
template <class T> inline void set_scalar(V128& r, T v) { r = vzero(); set_lane<T>(r, 0, v); }

// Aplica f lane a lane. N * sizeof(T) es 8 (forma de 64 bits: la mitad alta queda a 0) o 16.
template <class T, int N, class F> inline void vmap1(V128& d, const V128& a, F f) {
    V128 r = vzero();
    for (int i = 0; i < N; i++) set_lane<T>(r, i, (T)f(lane<T>(a, i)));
    d = r;
}
template <class T, int N, class F> inline void vmap2(V128& d, const V128& a, const V128& b, F f) {
    V128 r = vzero();
    for (int i = 0; i < N; i++) set_lane<T>(r, i, (T)f(lane<T>(a, i), lane<T>(b, i)));
    d = r;
}
// Variante con el valor previo del destino (mla, fmla, bsl, sra...).
template <class T, int N, class F> inline void vmap3(V128& d, const V128& a, const V128& b, F f) {
    V128 r = vzero();
    for (int i = 0; i < N; i++) set_lane<T>(r, i, (T)f(lane<T>(d, i), lane<T>(a, i), lane<T>(b, i)));
    d = r;
}

// Ensanchar: TD = tipo destino (doble ancho), TS = tipo fuente; off = N para las variantes "2"
// (leen la mitad alta de la fuente).
template <class TD, class TS, int N, class F> inline void vwiden2(V128& d, const V128& a, const V128& b, int off, F f) {
    V128 r = vzero();
    for (int i = 0; i < N; i++) set_lane<TD>(r, i, (TD)f((TD)lane<TS>(a, i + off), (TD)lane<TS>(b, i + off)));
    d = r;
}
template <class TD, class TS, int N, class F> inline void vwiden2acc(V128& d, const V128& a, const V128& b, int off, F f) {
    V128 r = vzero();
    for (int i = 0; i < N; i++) set_lane<TD>(r, i, (TD)f(lane<TD>(d, i), (TD)lane<TS>(a, i + off), (TD)lane<TS>(b, i + off)));
    d = r;
}
template <class TD, class TS, int N, class F> inline void vwiden1(V128& d, const V128& a, int off, F f) {
    V128 r = vzero();
    for (int i = 0; i < N; i++) set_lane<TD>(r, i, (TD)f((TD)lane<TS>(a, i + off)));
    d = r;
}
// "wide": primer operando ya es ancho (saddw/ssubw).
template <class TD, class TS, int N, class F> inline void vwide(V128& d, const V128& a, const V128& b, int off, F f) {
    V128 r = vzero();
    for (int i = 0; i < N; i++) set_lane<TD>(r, i, (TD)f(lane<TD>(a, i), (TD)lane<TS>(b, i + off)));
    d = r;
}
// Estrechar: N lanes de tipo TD calculados desde TS. upper=true (variantes "2") escribe la
// mitad alta y conserva la baja; si no, la mitad alta queda a 0.
template <class TD, class TS, int N, class F> inline void vnarrow1(V128& d, const V128& a, bool upper, F f) {
    V128 r = upper ? d : vzero();
    if (upper) std::memset(r.b + 8, 0, 8);
    for (int i = 0; i < N; i++) set_lane<TD>(r, i + (upper ? N : 0), (TD)f(lane<TS>(a, i)));
    d = r;
}
template <class TD, class TS, int N, class F> inline void vnarrow2(V128& d, const V128& a, const V128& b, bool upper, F f) {
    V128 r = upper ? d : vzero();
    if (upper) std::memset(r.b + 8, 0, 8);
    for (int i = 0; i < N; i++) set_lane<TD>(r, i + (upper ? N : 0), (TD)f(lane<TS>(a, i), lane<TS>(b, i)));
    d = r;
}
// Por pares: se concatenan los lanes de a y b; resultado[i] = f(src[2i], src[2i+1]).
template <class T, int N, class F> inline void vpair(V128& d, const V128& a, const V128& b, F f) {
    T src[2 * N];
    for (int i = 0; i < N; i++) { src[i] = lane<T>(a, i); src[N + i] = lane<T>(b, i); }
    V128 r = vzero();
    for (int i = 0; i < N; i++) set_lane<T>(r, i, (T)f(src[2 * i], src[2 * i + 1]));
    d = r;
}
// Reducción de todos los lanes (addv, umaxv...): R = tipo del acumulador.
// Reducción horizontal (addv, fmaxnmv...). El ARM reduce en árbol: op(op(a0,a1), op(a2,a3));
// con NaN señalizadores el orden importa, así que se replica exactamente.
template <class R, class T, class F> inline R vreduce_rec(const V128& a, int lo, int n, F& f) {
    if (n == 1) return (R)lane<T>(a, lo);
    return (R)f(vreduce_rec<R, T>(a, lo, n / 2, f), vreduce_rec<R, T>(a, lo + n / 2, n / 2, f));
}
template <class R, class T, int N, class F> inline R vreduce(const V128& a, F f) { return vreduce_rec<R, T>(a, 0, N, f); }
// Permutación genérica de bytes: r.b[i] = (idx[i] < 16 ? a : b).b[idx[i] & 15]
inline V128 vperm(const V128& a, const V128& b, const uint8_t* idx, int nbytes) {
    V128 r = vzero();
    for (int i = 0; i < nbytes; i++) r.b[i] = idx[i] < 16 ? a.b[idx[i]] : b.b[idx[i] - 16];
    return r;
}

// Replica el lane idx en todo un registro (para las formas "por elemento": fmla v0.4s, v1.4s, v2.s[1]).
template <class T> inline V128 vbcast(const V128& r, int idx) {
    V128 o;
    T v = lane<T>(r, idx);
    for (int i = 0; i < 16 / (int)sizeof(T); i++) set_lane<T>(o, i, v);
    return o;
}
// Comparación lane a lane -> máscara de unos (U = entero sin signo del mismo ancho que T).
template <class T, class U, int N, class P> inline void vcmp(V128& d, const V128& a, const V128& b, P p) {
    V128 r = vzero();
    for (int i = 0; i < N; i++) set_lane<U>(r, i, p(lane<T>(a, i), lane<T>(b, i)) ? (U)~U(0) : U(0));
    d = r;
}
// Suma por pares ensanchando (saddlp/uaddlp; acc=true para sadalp/uadalp).
template <class TD, class TS, int N, bool ACC> inline void vaddlp(V128& d, const V128& a) {
    V128 r = vzero();
    for (int i = 0; i < N; i++) {
        TD s = (TD)((TD)lane<TS>(a, 2 * i) + (TD)lane<TS>(a, 2 * i + 1));
        if (ACC) s = (TD)(s + lane<TD>(d, i));
        set_lane<TD>(r, i, s);
    }
    d = r;
}
// SSHL/USHL/SRSHL/URSHL: desplazamiento por el byte bajo (con signo) del otro operando.
// Positivo = izquierda, negativo = derecha (aritmético si T tiene signo). round = variantes "R".
template <class T> inline T neon_shl(T a, int8_t s, bool round) {
    constexpr int W = sizeof(T) * 8;
    using I = std::conditional_t<std::is_signed_v<T>, __int128, unsigned __int128>;
    I v = a;
    if (s >= 0) return s >= W ? T(0) : (T)(v << s);
    int r = -s;
    if (r > W) return round ? T(0) : (std::is_signed_v<T> && a < 0 ? T(-1) : T(0));
    I add = round ? (I(1) << (r - 1)) : 0;
    return (T)((v + add) >> r);
}
// Desplazamiento a la derecha por inmediato (sshr/ushr/srshr/urshr), r en 1..W.
template <class T> inline T neon_shr(T a, int r, bool round) {
    using I = std::conditional_t<std::is_signed_v<T>, __int128, unsigned __int128>;
    I v = a;
    I add = round ? (I(1) << (r - 1)) : 0;
    return (T)((v + add) >> r);
}
// SQDMULH / SQRDMULH (saturan solo en el caso MIN*MIN).
template <class T> inline T sqdmulh(T a, T b, bool round) {
    constexpr int W = sizeof(T) * 8;
    __int128 p = (__int128)a * b * 2;
    if (round) p += (__int128)1 << (W - 1);
    return sat<T, __int128>(p >> W);
}

// ---------------------------------------------------------------- flags
// Suma con acarreo; si set, actualiza NZCV como ADDS/ADCS/SUBS/SBCS.
template <class U> inline U addc(Ctx* c, U a, U b, U cin, bool set) {
    static_assert(std::is_unsigned_v<U>);
    U r = (U)(a + b + cin);
    if (set) {
        using S = std::make_signed_t<U>;
        c->n = (S)r < 0;
        c->z = r == 0;
        // acarreo sin signo: hay carry si r < a, o si r == a y hubo cin con b == todo-unos
        c->c = cin ? (r <= a) : (r < a);
        c->v = (S)((a ^ r) & (b ^ r)) < 0;
    }
    return r;
}
template <class U> inline void nz(Ctx* c, U r) {   // flags lógicos (ANDS/TST/BICS): C=V=0
    using S = std::make_signed_t<U>;
    c->n = (S)r < 0; c->z = r == 0; c->c = 0; c->v = 0;
}
inline void set_nzcv(Ctx* c, unsigned f) { c->n = (f >> 3) & 1; c->z = (f >> 2) & 1; c->c = (f >> 1) & 1; c->v = f & 1; }
inline unsigned get_nzcv(const Ctx* c) { return (c->n << 3) | (c->z << 2) | (c->c << 1) | c->v; }

// Códigos de condición en el orden de la codificación AArch64.
inline bool cond(const Ctx* c, int cc) {
    bool r;
    switch (cc >> 1) {
        case 0: r = c->z; break;                       // eq / ne
        case 1: r = c->c; break;                       // hs / lo
        case 2: r = c->n; break;                       // mi / pl
        case 3: r = c->v; break;                       // vs / vc
        case 4: r = c->c && !c->z; break;              // hi / ls
        case 5: r = c->n == c->v; break;               // ge / lt
        case 6: r = c->n == c->v && !c->z; break;      // gt / le
        default: return true;                          // al / nv
    }
    return (cc & 1) ? !r : r;
}

// ---------------------------------------------------------------- enteros
template <class U> inline U ror(U v, unsigned s) { s &= sizeof(U) * 8 - 1; return s ? (U)((v >> s) | (v << (sizeof(U) * 8 - s))) : v; }
template <class U> inline U asr(U v, unsigned s) { using S = std::make_signed_t<U>; return (U)((S)v >> s); }
template <class U> inline U clz(U v) { return (U)std::countl_zero(v); }
template <class U> inline U cls(U v) { using S = std::make_signed_t<U>; return (U)(std::countl_zero((U)(v ^ (U)((S)v >> 1))) - 1); }
template <class U> inline U rbit(U v) { U r = 0; for (unsigned i = 0; i < sizeof(U) * 8; i++) r |= (U)(((v >> i) & 1) << (sizeof(U) * 8 - 1 - i)); return r; }
// División AArch64: dividir entre 0 da 0; INT_MIN / -1 da INT_MIN (sin trap).
template <class S> inline S sdiv(S a, S b) { if (b == 0) return 0; if (b == -1) return (S)(0 - (std::make_unsigned_t<S>)a); return a / b; }
template <class U> inline U udiv(U a, U b) { return b ? a / b : 0; }
inline uint64_t umulh(uint64_t a, uint64_t b) { return (uint64_t)(((unsigned __int128)a * b) >> 64); }
inline uint64_t smulh(uint64_t a, uint64_t b) { return (uint64_t)(((__int128)(int64_t)a * (int64_t)b) >> 64); }
// Extracción de campos de bits: ubfm/sbfm (base de lsl/lsr/asr/ubfx/sbfx/uxt/sxt...).
template <class U> inline U ubfm(U src, unsigned immr, unsigned imms) {
    constexpr unsigned W = sizeof(U) * 8;
    if (imms >= immr) { unsigned len = imms - immr + 1; U m = len == W ? ~U(0) : (U)((U(1) << len) - 1); return (U)((src >> immr) & m); }
    unsigned len = imms + 1; U m = len == W ? ~U(0) : (U)((U(1) << len) - 1); return (U)((src & m) << (W - immr));
}
template <class U> inline U sbfm(U src, unsigned immr, unsigned imms) {
    constexpr unsigned W = sizeof(U) * 8;
    using S = std::make_signed_t<U>;
    if (imms >= immr) { unsigned len = imms - immr + 1; return (U)((S)(U)(src << (W - 1 - imms)) >> (W - len)); }
    unsigned len = imms + 1; U field = (U)((S)(U)(src << (W - len)) >> (W - len)); return (U)(field << (W - immr));
}
template <class U> inline U bfm(U dst, U src, unsigned immr, unsigned imms) {
    constexpr unsigned W = sizeof(U) * 8;
    if (imms >= immr) { unsigned len = imms - immr + 1; U m = len == W ? ~U(0) : (U)((U(1) << len) - 1); return (U)((dst & ~m) | ((src >> immr) & m)); }
    unsigned len = imms + 1; U m = len == W ? ~U(0) : (U)((U(1) << len) - 1); unsigned sh = W - immr;
    return (U)((dst & ~(U)(m << sh)) | (U)((src & m) << sh));
}

// Saturaciones para NEON (sqadd, sqxtn, ...). El bit QC de FPSR no se modela.
template <class T, class W> inline T sat(W v) {
    if (v > (W)std::numeric_limits<T>::max()) return std::numeric_limits<T>::max();
    if (v < (W)std::numeric_limits<T>::min()) return std::numeric_limits<T>::min();
    return (T)v;
}

// ---------------------------------------------------------------- coma flotante
// x86 y AArch64 dan el mismo resultado IEEE salvo en los NaN. Estas funciones replican
// la propagación de NaN de AArch64 con FPCR.DN = 0 (lo normal en Linux/Android).
template <class F> struct fbits;
template <> struct fbits<float> { using U = uint32_t; static constexpr U qbit = 0x00400000u, dnan = 0x7fc00000u; };
template <> struct fbits<double> { using U = uint64_t; static constexpr U qbit = 0x0008000000000000ull, dnan = 0x7ff8000000000000ull; };
template <class F> inline bool is_snan(F a) { return std::isnan(a) && !(std::bit_cast<typename fbits<F>::U>(a) & fbits<F>::qbit); }
template <class F> inline F quiet(F a) { return std::bit_cast<F>((typename fbits<F>::U)(std::bit_cast<typename fbits<F>::U>(a) | fbits<F>::qbit)); }
template <class F> inline F default_nan() { return std::bit_cast<F>(fbits<F>::dnan); }
template <class F> inline F nan2(F a, F b) {   // FPProcessNaNs: SNaN antes que QNaN, operando 1 antes que 2
    if (is_snan(a)) return quiet(a);
    if (is_snan(b)) return quiet(b);
    if (std::isnan(a)) return a;
    if (std::isnan(b)) return b;
    return default_nan<F>();
}
template <class F> inline F nan3(F a, F b, F c) {
    if (is_snan(a)) return quiet(a);
    if (is_snan(b)) return quiet(b);
    if (is_snan(c)) return quiet(c);
    if (std::isnan(a)) return a;
    if (std::isnan(b)) return b;
    if (std::isnan(c)) return c;
    return default_nan<F>();
}
template <class F> inline F fadd(F a, F b) { F r = a + b; return std::isnan(r) ? nan2(a, b) : r; }
template <class F> inline F fsub(F a, F b) { F r = a - b; return std::isnan(r) ? nan2(a, b) : r; }
template <class F> inline F fmul(F a, F b) { F r = a * b; return std::isnan(r) ? nan2(a, b) : r; }
template <class F> inline F fdiv(F a, F b) { F r = a / b; return std::isnan(r) ? nan2(a, b) : r; }
template <class F> inline F fsqrt(F a) { F r = std::sqrt(a); return std::isnan(r) ? (std::isnan(a) ? (is_snan(a) ? quiet(a) : a) : default_nan<F>()) : r; }
template <class F> inline F fneg(F a) { return std::bit_cast<F>((typename fbits<F>::U)(std::bit_cast<typename fbits<F>::U>(a) ^ ((typename fbits<F>::U)1 << (sizeof(F) * 8 - 1)))); }
template <class F> inline F fabs_(F a) { return std::bit_cast<F>((typename fbits<F>::U)(std::bit_cast<typename fbits<F>::U>(a) & ~((typename fbits<F>::U)1 << (sizeof(F) * 8 - 1)))); }
// FMA fusionado (un solo redondeo): fmadd, fmla... d = acc + a*b
template <class F> inline F fmuladd(F acc, F a, F b) {
    if (std::isnan(acc) || std::isnan(a) || std::isnan(b)) {
        // inf*0 + QNaN da NaN por defecto; el resto propaga en orden acc, a, b
        bool inf_zero = (std::isinf(a) && b == 0) || (std::isinf(b) && a == 0);
        if (!is_snan(acc) && std::isnan(acc) && !is_snan(a) && !is_snan(b) && inf_zero) return default_nan<F>();
        return nan3(acc, a, b);
    }
    F r = std::fma(a, b, acc);
    return std::isnan(r) ? default_nan<F>() : r;
}
// fmin/fmax: con NaN devuelven NaN; -0 < +0.
template <class F> inline F fmax_(F a, F b) {
    if (std::isnan(a) || std::isnan(b)) return nan2(a, b);
    if (a == 0 && b == 0) return std::signbit(a) ? b : a;
    return a > b ? a : b;
}
template <class F> inline F fmin_(F a, F b) {
    if (std::isnan(a) || std::isnan(b)) return nan2(a, b);
    if (a == 0 && b == 0) return std::signbit(a) ? a : b;
    return a < b ? a : b;
}
// fmaxnm/fminnm: un QNaN frente a un número devuelve el número.
template <class F> inline F fmaxnm(F a, F b) {
    if (std::isnan(a) && !is_snan(a) && !std::isnan(b)) return b;
    if (std::isnan(b) && !is_snan(b) && !std::isnan(a)) return a;
    return fmax_(a, b);
}
template <class F> inline F fminnm(F a, F b) {
    if (std::isnan(a) && !is_snan(a) && !std::isnan(b)) return b;
    if (std::isnan(b) && !is_snan(b) && !std::isnan(a)) return a;
    return fmin_(a, b);
}
// FCMP: igual 0110, menor 1000, mayor 0010, sin orden 0011.
template <class F> inline void fcmp(Ctx* c, F a, F b) {
    if (std::isnan(a) || std::isnan(b)) set_nzcv(c, 0x3);
    else if (a == b) set_nzcv(c, 0x6);
    else if (a < b) set_nzcv(c, 0x8);
    else set_nzcv(c, 0x2);
}
// Conversión float -> entero con saturación (NaN -> 0), con el redondeo pedido.
enum Round { RN = 0, RP = 1, RM = 2, RZ = 3, RA = 4 };  // nearest-even, +inf, -inf, cero, ties-away
template <class F> inline F round_to(F a, int mode) {
    switch (mode) {
        case RN: return std::nearbyint(a);   // el modo del host es nearest-even (como FPCR por defecto)
        case RP: return std::ceil(a);
        case RM: return std::floor(a);
        case RZ: return std::trunc(a);
        default: return std::round(a);       // ties away from zero
    }
}
template <class I, class F> inline I fcvt_int(F a, int mode) {
    if (std::isnan(a)) return 0;
    F r = round_to(a, mode);
    if (r >= (F)std::numeric_limits<I>::max()) return std::numeric_limits<I>::max();
    if (r <= (F)std::numeric_limits<I>::min()) return std::numeric_limits<I>::min();
    return (I)r;
}
// FRINT*: redondeo a entero manteniendo el tipo; NaN se propaga como en las operaciones.
// FCVT desde half (IEEE binario16) a float/double. Siempre exacto; NaN: se silencia y se
// conserva la carga útil (FPConvert del ARM con FPCR.DN = 0).
template <class F> inline F half_to(uint16_t h) {
    using U = typename fbits<F>::U;
    constexpr int MB = std::numeric_limits<F>::digits - 1;          // bits de mantisa (23 / 52)
    constexpr int EB = sizeof(F) * 8 - 1 - MB;                      // bits de exponente (8 / 11)
    constexpr int BIAS = (1 << (EB - 1)) - 1;
    U sign = (U)(h >> 15) << (sizeof(F) * 8 - 1);
    int e = (h >> 10) & 31;
    U m = h & 0x3ff;
    if (e == 31) {
        U inf = (U)((1u << EB) - 1) << MB;
        return std::bit_cast<F>((U)(sign | inf | (m ? (fbits<F>::qbit | (m << (MB - 10))) : 0)));
    }
    if (e == 0) {
        if (!m) return std::bit_cast<F>(sign);
        while (!(m & 0x400)) { m <<= 1; e--; }    // normaliza el subnormal
        e++;
        m &= 0x3ff;
    }
    return std::bit_cast<F>((U)(sign | ((U)(e - 15 + BIAS) << MB) | (m << (MB - 10))));
}

// FCVT hacia half (IEEE binario16, FPCR.AHP = 0) desde float/double, redondeo al par más
// cercano (FPCR.RMode = RN). NaN: se silencia y se conservan los 10 bits altos de la carga
// útil (FPCR.DN = 0). Desbordamiento -> inf; valores muy pequeños -> subnormal o 0 con signo.
template <class F> inline uint16_t to_half(F x) {
    using U = typename fbits<F>::U;
    constexpr int MB = std::numeric_limits<F>::digits - 1;
    constexpr int EB = sizeof(F) * 8 - 1 - MB;
    constexpr int BIAS = (1 << (EB - 1)) - 1;
    U b = std::bit_cast<U>(x);
    uint16_t sign = (uint16_t)((b >> (sizeof(F) * 8 - 1)) << 15);
    int e = (int)((b >> MB) & ((1u << EB) - 1));
    U m = b & (((U)1 << MB) - 1);
    if (e == (1 << EB) - 1) return (uint16_t)(sign | 0x7c00 | (m ? 0x200 | (m >> (MB - 10)) : 0));
    if (e == 0) return sign;                       // ±0 o subnormal de F: muy por debajo de 2^-25
    int he = e - BIAS + 15;                        // exponente en half
    if (he >= 31) return (uint16_t)(sign | 0x7c00);
    int shift = MB - 10 + (he <= 0 ? 1 - he : 0);  // bits que sobran (más si el half es subnormal)
    if (shift > MB + 1) return sign;               // menos de la mitad del menor subnormal
    U full = ((U)1 << MB) | m;
    U q = full >> shift, rem = full & (((U)1 << shift) - 1), half = (U)1 << (shift - 1);
    if (rem > half || (rem == half && (q & 1))) q++;
    // Si el redondeo arrastra (q == 0x800, o 0x400 en subnormal) el exponente sube solo.
    return (uint16_t)(sign | (he <= 0 ? q : (((U)he << 10) + q - 0x400)));
}

template <class F> inline F frint(F a, int mode) {
    if (std::isnan(a)) return is_snan(a) ? quiet(a) : a;
    return round_to(a, mode);
}

}  // namespace rt
