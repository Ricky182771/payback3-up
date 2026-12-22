// libm_probe.c — evalúa las 29 funciones de libm que importa libpayback3.so sobre un conjunto
// FIJO de entradas y escribe los resultados crudos, uno por función (tarea 9b de M2).
//
// Se compila igual para el teléfono (enlazado dinámico: usa la libm.so de bionic del sistema,
// la misma que usaría el juego) y para el PC (glibc, la que usan hoy los shims del runtime).
// tools/libm/libm_compare.py cuenta las diferencias bit a bit.
//
//   NDK:  aarch64-linux-android28-clang -O2 -fno-builtin -ffp-contract=off libm_probe.c -lm
//   PC:   clang -O2 -fno-builtin -ffp-contract=off libm_probe.c -lm
// -fno-builtin: que el compilador no pliegue ni sustituya las llamadas (lroundf, ldexpf...).
//
// Uso: libm_probe DIR_SALIDA
#define _GNU_SOURCE
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N (1u << 21)   // entradas por función

static char g_dir[512];
static uint64_t g_rng;

static uint64_t next(void) {   // splitmix64: mismo flujo en las dos plataformas
    uint64_t z = (g_rng += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
static float bits_f(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
static double bits_d(uint64_t b) { double d; memcpy(&d, &b, 8); return d; }

// Entrada i de un float: la mitad recorre todos los patrones de bits (paso 2^11 con ruido en
// los bits bajos), la otra mitad es uniforme en [-r, r] (donde vive el código del juego).
static float in_f(uint32_t i, float r) {
    if (i < N / 2) return bits_f((i << 11) | (uint32_t)(next() & 0x7ff));
    return (float)(((double)(next() >> 11) / 9007199254740992.0 * 2 - 1) * r);
}
static double in_d(uint32_t i, double r) {
    if (i < N / 2) return bits_d(next());
    return ((double)(next() >> 11) / 9007199254740992.0 * 2 - 1) * r;
}

// Otro índice para el segundo argumento (si no, x e y compartirían los bits altos).
static uint32_t perm(uint32_t i) { return (i * 2654435761u) & (N - 1); }

static void out(const char* name, const void* p, size_t bytes) {
    char path[600];
    snprintf(path, sizeof path, "%s/%s.bin", g_dir, name);
    FILE* f = fopen(path, "wb");
    if (!f || fwrite(p, 1, bytes, f) != bytes) { perror(path); exit(1); }
    fclose(f);
}

typedef float (*F1)(float);
typedef double (*D1)(double);

static void run_f1(const char* name, F1 fn, float r) {
    static float res[N];
    g_rng = 1;
    for (uint32_t i = 0; i < N; i++) res[i] = fn(in_f(i, r));
    out(name, res, sizeof res);
}
static void run_d1(const char* name, D1 fn, double r) {
    static double res[N];
    g_rng = 2;
    for (uint32_t i = 0; i < N; i++) res[i] = fn(in_d(i, r));
    out(name, res, sizeof res);
}

int main(int argc, char** argv) {
    if (argc != 2) { fprintf(stderr, "uso: %s DIR\n", argv[0]); return 2; }
    snprintf(g_dir, sizeof g_dir, "%s", argv[1]);
    // float -> float
    run_f1("sinf", sinf, 100); run_f1("cosf", cosf, 100); run_f1("tanf", tanf, 100);
    run_f1("expf", expf, 90); run_f1("exp2f", exp2f, 130); run_f1("logf", logf, 1e6f);
    run_f1("log2f", log2f, 1e6f); run_f1("log10f", log10f, 1e6f); run_f1("log1pf", log1pf, 100);
    run_f1("cbrtf", cbrtf, 1e6f); run_f1("asinf", asinf, 1); run_f1("acosf", acosf, 1);
    run_f1("atanf", atanf, 100); run_f1("tanhf", tanhf, 10); run_f1("coshf", coshf, 90);
    // double -> double
    run_d1("cos", cos, 100); run_d1("cosh", cosh, 700); run_d1("sinh", sinh, 700); run_d1("asinh", asinh, 1e6);
    // float -> entero (resultado no especificado fuera de rango: también interesa)
    {
        static int64_t a[N], b[N];
        g_rng = 3;
        for (uint32_t i = 0; i < N; i++) { float x = in_f(i, 1e5f); a[i] = lroundf(x); b[i] = llrintf(x); }
        out("lroundf", a, sizeof a);
        out("llrintf", b, sizeof b);
    }
    // sincosf / sincos: dos salidas
    {
        static float s[2 * N];
        g_rng = 4;
        for (uint32_t i = 0; i < N; i++) sincosf(in_f(i, 100), &s[2 * i], &s[2 * i + 1]);
        out("sincosf", s, sizeof s);
        static double d[2 * N];
        g_rng = 5;
        for (uint32_t i = 0; i < N; i++) sincos(in_d(i, 100), &d[2 * i], &d[2 * i + 1]);
        out("sincos", d, sizeof d);
    }
    // dos argumentos
    {
        static float r[N];
        g_rng = 6;
        for (uint32_t i = 0; i < N; i++) { float x = in_f(i, 100), y = in_f(perm(i), 100); r[i] = atan2f(x, y); }
        out("atan2f", r, sizeof r);
        g_rng = 7;
        for (uint32_t i = 0; i < N; i++) { float x = fabsf(in_f(i, 50)), y = in_f(perm(i), 20); r[i] = powf(x, y); }
        out("powf", r, sizeof r);
        g_rng = 8;
        for (uint32_t i = 0; i < N; i++) { float x = in_f(i, 1e4f), y = in_f(perm(i), 100); r[i] = fmodf(x, y); }
        out("fmodf", r, sizeof r);
        g_rng = 9;
        for (uint32_t i = 0; i < N; i++) { float x = in_f(i, 1e4f); int e = (int)(next() % 600) - 300; r[i] = ldexpf(x, e); }
        out("ldexpf", r, sizeof r);
        static double d[N];
        g_rng = 10;
        for (uint32_t i = 0; i < N; i++) { double x = fabs(in_d(i, 50)), y = in_d(perm(i), 50); d[i] = pow(x, y); }
        out("pow", d, sizeof d);
        static struct { double m; int64_t e; } fx[N];
        g_rng = 11;
        for (uint32_t i = 0; i < N; i++) { int e; fx[i].m = frexp(in_d(i, 1e6), &e); fx[i].e = e; }
        out("frexp", fx, sizeof fx);
    }
    printf("libm_probe: 29 funciones x %u entradas -> %s\n", N, g_dir);
    return 0;
}
