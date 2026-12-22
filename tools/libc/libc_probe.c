// libc_probe.c — sonda de comportamiento de libc (tarea 0 de M3).
//
// Mide lo que puede diferir entre bionic (teléfono) y glibc (PC) en las funciones que importa el
// juego: secuencias de rand/rand_r con varias semillas, orden de qsort con empates, strto* en
// casos difíciles, snprintf con %f/%g y la magnitud del resultado de strcmp/memcmp.
// Escribe un fichero de texto por sección en DIR; tools/libc/libc_compare.py los compara.
// Se compila igual en las dos plataformas (sin nada específico):
//   PC:       clang -O2 -fno-builtin libc_probe.c -o libc_probe
//   teléfono: aarch64-linux-android28-clang -O2 -fno-builtin libc_probe.c -o libc_probe
// Con -DPROBE_PREFIX=bionic_ llama a bionic_rand, bionic_qsort... (la libc recompilada, tarea 1).
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifdef PROBE_EXTERNAL
// Las funciones las aporta quien enlaza (tarea 1: la bionic recompilada).
int p_rand(void); void p_srand(unsigned); int p_rand_r(unsigned*);
void p_qsort(void*, size_t, size_t, int (*)(const void*, const void*));
float p_strtof(const char*, char**); double p_strtod(const char*, char**); long double p_strtold(const char*, char**);
long p_strtol(const char*, char**, int); long long p_strtoll(const char*, char**, int);
unsigned long p_strtoul(const char*, char**, int); unsigned long long p_strtoull(const char*, char**, int);
int p_atoi(const char*); long long p_atoll(const char*);
int p_snprintf(char*, size_t, const char*, ...);
int p_strcmp(const char*, const char*); int p_strncmp(const char*, const char*, size_t); int p_memcmp(const void*, const void*, size_t);
double p_wcstod(const wchar_t*, wchar_t**); float p_wcstof(const wchar_t*, wchar_t**);
int* p_errno(void);
#define ERRNO (*p_errno())
#else
#define p_rand rand
#define p_srand srand
#define p_rand_r rand_r
#define p_qsort qsort
#define p_strtof strtof
#define p_strtod strtod
#define p_strtold strtold
#define p_strtol strtol
#define p_strtoll strtoll
#define p_strtoul strtoul
#define p_strtoull strtoull
#define p_atoi atoi
#define p_atoll atoll
#define p_snprintf snprintf
#define p_strcmp strcmp
#define p_strncmp strncmp
#define p_memcmp memcmp
#define p_wcstod wcstod
#define p_wcstof wcstof
#define ERRNO errno
#endif

static FILE* open_out(const char* dir, const char* name) {
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE* f = fopen(p, "w");
    if (!f) { perror(p); exit(1); }
    return f;
}

static const unsigned kSeeds[] = {0, 1, 7, 42, 0x5a4d5, 12345, 0x7fffffff, 0x80000000u, 0xdeadbeefu, 0xffffffffu};
#define NSEEDS (sizeof kSeeds / sizeof *kSeeds)

static void prng(const char* dir) {
    FILE* f = open_out(dir, "rand.txt");
    for (size_t s = 0; s < NSEEDS; s++) {
        p_srand(kSeeds[s]);
        fprintf(f, "srand(%u):", kSeeds[s]);
        for (int i = 0; i < 2000; i++) fprintf(f, " %d", p_rand());
        fprintf(f, "\n");
    }
    fclose(f);
    f = open_out(dir, "rand_r.txt");
    for (size_t s = 0; s < NSEEDS; s++) {
        unsigned st = kSeeds[s];
        fprintf(f, "rand_r(%u):", kSeeds[s]);
        for (int i = 0; i < 2000; i++) fprintf(f, " %d", p_rand_r(&st));
        fprintf(f, " | estado final %u\n", st);
    }
    fclose(f);
}

// qsort: elementos {clave, índice original}; el comparador mira solo la clave, así que los
// elementos con la misma clave empatan y el orden final de sus índices depende del algoritmo.
struct Elem { int key, idx; };
static int cmp_key(const void* a, const void* b) {
    int x = ((const struct Elem*)a)->key, y = ((const struct Elem*)b)->key;
    return x < y ? -1 : x > y;
}
static int cmp_key_float(const void* a, const void* b) {   // estilo "return a - b" con floats
    float d = (float)((const struct Elem*)a)->key - (float)((const struct Elem*)b)->key;
    return d < 0 ? -1 : d > 0 ? 1 : 0;
}
static void sorts(const char* dir) {
    FILE* f = open_out(dir, "qsort.txt");
    static const int sizes[] = {2, 3, 5, 6, 7, 8, 12, 16, 40, 41, 100, 257, 1000, 5000};
    static const int ranges[] = {1, 2, 3, 10, 50};
    static struct Elem e[5000];
    for (size_t si = 0; si < sizeof sizes / sizeof *sizes; si++)
        for (size_t ri = 0; ri < sizeof ranges / sizeof *ranges; ri++)
            for (int pattern = 0; pattern < 4; pattern++) {
                int n = sizes[si];
                unsigned st = (unsigned)(n * 131 + ranges[ri] * 7 + pattern);
                for (int i = 0; i < n; i++) {
                    // xorshift propio: la entrada no depende de la libc
                    st ^= st << 13, st ^= st >> 17, st ^= st << 5;
                    int k = (int)(st % (unsigned)ranges[ri]);
                    if (pattern == 1) k = i * ranges[ri] / n;                 // ya ordenado (con empates)
                    if (pattern == 2) k = (n - i) * ranges[ri] / n;           // al revés
                    e[i].key = k, e[i].idx = i;
                }
                p_qsort(e, (size_t)n, sizeof *e, pattern == 3 ? cmp_key_float : cmp_key);
                fprintf(f, "n=%d rango=%d patrón=%d:", n, ranges[ri], pattern);
                for (int i = 0; i < n; i++) fprintf(f, " %d", e[i].idx);
                fprintf(f, "\n");
            }
    fclose(f);
}

static const char* const kNums[] = {
    "0", "-0", "1", "0.1", "0.2", "0.3", "1e23", "8.589973e9", "2.2250738585072011e-308", "2.2250738585072012e-308",
    "4.9406564584124654e-324", "2.4703282292062327e-324", "2.4703282292062328e-324", "1e-400", "1e400", "-1e400",
    "1.00000005960464477539062499", "1.000000059604644775390625", "1.00000005960464477539062501",
    "3.4028235677973366e38", "3.4028235677973367e38", "1.4e-45", "7.0064923216240854e-46", "7.0064923216240862e-46",
    "1.17549421e-38", "1.17549435e-38", "0x1p-149", "0x1.fffffep127", "0x1.0000008p0", "0x1p-1074", "0x1.8p-1075",
    "inf", "-INF", "infinity", "nan", "-nan", "nan(123)", "nan(0x7ff)", "  +12.5e+3xyz", "\t-.5", ".", "e5", "1e", "1e+",
    "0x", "0x.p1", "1.5e-7", "123456789012345678901234567890", "0.000000000000000000000000000001234567890123456789",
    "9007199254740993", "9007199254740992.5", "4503599627370496.5", "4503599627370497.5", "1.7976931348623157e308",
    "1.7976931348623158e308", "1.7976931348623159e308", "3.14159265358979323846264338327950288", "2.71828182845904523536",
    "100000000000000000000000.0", "5e-324", "1,5", "١٢٣", "0b101", "1_000", "+-1",
};
static const char* const kInts[] = {
    "0", "-0", "42", "-42", "  +17abc", "0x1F", "0X1f", "017", "08", "0b1", "2147483647", "2147483648", "-2147483648",
    "-2147483649", "4294967295", "4294967296", "9223372036854775807", "9223372036854775808", "-9223372036854775808",
    "-9223372036854775809", "18446744073709551615", "18446744073709551616", "-1", "", "-", "0x", "z", "  ", "1e3",
};
static void strto(const char* dir) {
    FILE* f = open_out(dir, "strto.txt");
    for (size_t i = 0; i < sizeof kNums / sizeof *kNums; i++) {
        const char* s = kNums[i];
        char* end;
        ERRNO = 0; float vf = p_strtof(s, &end); int ef = ERRNO; long of = end - s;
        uint32_t bf; memcpy(&bf, &vf, 4);
        ERRNO = 0; double vd = p_strtod(s, &end); int ed = ERRNO; long od = end - s;
        uint64_t bd; memcpy(&bd, &vd, 8);
        ERRNO = 0; long double vl = p_strtold(s, &end); int el = ERRNO; long ol = end - s;
        // long double: 128 bits en arm64 y 80 en x86; se compara su valor redondeado a double
        // y con 36 dígitos (lo que cabe en el de 80 bits coincide si ambos son correctos).
        double vld = (double)vl; uint64_t bld; memcpy(&bld, &vld, 8);
        fprintf(f, "%-40s strtof=%08x end=%ld errno=%d | strtod=%016llx end=%ld errno=%d | strtold->double=%016llx end=%ld errno=%d\n",
                s, bf, of, ef, (unsigned long long)bd, od, ed, (unsigned long long)bld, ol, el);
    }
    for (size_t i = 0; i < sizeof kInts / sizeof *kInts; i++) {
        const char* s = kInts[i];
        char* end;
        fprintf(f, "%-24s", s);
        static const int bases[] = {0, 10, 16, 8, 2, 36};
        for (size_t b = 0; b < 6; b++) {
            ERRNO = 0; long v1 = p_strtol(s, &end, bases[b]); int e1 = ERRNO; long o1 = end - s;
            ERRNO = 0; long long v2 = p_strtoll(s, &end, bases[b]); int e2 = ERRNO;
            ERRNO = 0; unsigned long v3 = p_strtoul(s, &end, bases[b]); int e3 = ERRNO; long o3 = end - s;
            ERRNO = 0; unsigned long long v4 = p_strtoull(s, &end, bases[b]); int e4 = ERRNO;
            fprintf(f, " b%d: %ld/%d/%ld %lld/%d %lu/%d/%ld %llu/%d", bases[b], v1, e1, o1, v2, e2, v3, e3, o3, v4, e4);
        }
        fprintf(f, " atoi=%d atoll=%lld\n", p_atoi(s), p_atoll(s));
    }
    // wcsto*: mismas cadenas en wchar_t
    for (size_t i = 0; i < sizeof kNums / sizeof *kNums; i++) {
        wchar_t w[128];
        size_t k = 0;
        for (const unsigned char* p = (const unsigned char*)kNums[i]; *p && k < 127; p++) w[k++] = *p;
        w[k] = 0;
        wchar_t* end;
        float vf = p_wcstof(w, &end); long of = end - w;
        double vd = p_wcstod(w, &end); long od = end - w;
        uint32_t bf; memcpy(&bf, &vf, 4);
        uint64_t bd; memcpy(&bd, &vd, 8);
        fprintf(f, "wcs %-36s wcstof=%08x end=%ld | wcstod=%016llx end=%ld\n", kNums[i], bf, of, (unsigned long long)bd, od);
    }
    fclose(f);
}

static void printf_float(const char* dir) {
    FILE* f = open_out(dir, "snprintf.txt");
    // Formatos que usa el juego (tarea 0, 0_libc_imports.md) y algunos más.
    static const char* const fmts[] = {"%f", "%+g", "%.1f", "%.2f", "%g", "%e", "%.17g", "%a", "%.0f", "%10.3f", "%-8.1e"};
    static const double vals[] = {0.0, -0.0, 0.5, 1.5, 2.5, -2.5, 0.05, 0.15, 0.25, 0.35, 0.45, 1.005, 2.675, 1e-5, 123456.789,
                                  1e21, 1e22, 9.999999e-5, 0.1, 1.0 / 3, 2.0 / 3, 1e300, 4.9406564584124654e-324,
                                  3.4028234663852886e38, 16777217.0, 0.125, 0.375, 99.95, 99.995, -1e-300};
    char buf[512];
    for (size_t i = 0; i < sizeof fmts / sizeof *fmts; i++)
        for (size_t j = 0; j < sizeof vals / sizeof *vals; j++) {
            int n = p_snprintf(buf, sizeof buf, fmts[i], vals[j]);
            fprintf(f, "%s(%a) = [%s] %d\n", fmts[i], vals[j], buf, n);
        }
    static const double sp[] = {1.0 / 0.0, -1.0 / 0.0, 0.0 / 0.0};
    for (size_t j = 0; j < 3; j++) {
        p_snprintf(buf, sizeof buf, "%f %g %e %F", sp[j], sp[j], sp[j], sp[j]);
        fprintf(f, "especial %d = [%s]\n", (int)j, buf);
    }
    fclose(f);
}

static void compares(const char* dir) {
    FILE* f = open_out(dir, "cmp.txt");
    static const char* const s[] = {"", "a", "b", "abc", "abd", "ab", "abcd", "\x80", "\xff", "z", "A", "Z", "0"};
    int n = sizeof s / sizeof *s;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
            fprintf(f, "%d %d: strcmp=%d strncmp2=%d memcmp=%d\n", i, j, p_strcmp(s[i], s[j]), p_strncmp(s[i], s[j], 2),
                    p_memcmp(s[i], s[j], strlen(s[i]) < strlen(s[j]) ? strlen(s[i]) + 1 : strlen(s[j]) + 1));
    fclose(f);
}

int main(int argc, char** argv) {
    if (argc != 2) { fprintf(stderr, "uso: %s DIR_SALIDA\n", argv[0]); return 2; }
    prng(argv[1]);
    sorts(argv[1]);
    strto(argv[1]);
    printf_float(argv[1]);
    compares(argv[1]);
    printf("libc_probe: hecho -> %s\n", argv[1]);
    return 0;
}
