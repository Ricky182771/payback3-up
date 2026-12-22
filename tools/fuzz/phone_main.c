// phone_main.c — banda "celular" del fuzz a 3 bandas (Galaxy A15 5G, ARMv8.2).
//
// Binario estático (aarch64-linux-android28-clang -static) que se ejecuta con adb shell desde
// /data/local/tmp/pb3m2/. Lee vectors.bin (tools/py/fuzz.py), ejecuta cada caso con su stub
// (stubs.S, generado de antemano: nada se genera en tiempo de ejecución) y escribe la salida
// en formato FZR, igual que tests/test_fuzz.cpp.
//
// Uso: pb3fuzz vectors.bin salida.bin
#define _GNU_SOURCE
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <ucontext.h>

#pragma pack(push, 1)
typedef struct {
    uint64_t x[31], sp;
    uint32_t nzcv, fpcr;
    uint8_t v[32][16];
} State;
typedef struct { uint32_t idx; uint8_t b[16]; } Chunk;
typedef struct {
    uint32_t fault, ndirty;   // 0 ok, 1 excepción, 2 no ejecutado aquí
    State st;
    Chunk ch[8];
} Rec;
typedef struct { uint32_t id, pad; State in; Rec unicorn; } Vec;
#pragma pack(pop)
_Static_assert(sizeof(State) == 776 && sizeof(Rec) == 944, "formato");

int pb_run(const State* in, State* out, void (*stub)(void));
void pb_fault_landing(void);
extern void (*const pb_stub_table[])(void);
extern const uint64_t pb_stub_count;

// Durante el caso TPIDR_EL0 y sp tienen valores de prueba: el manejador no puede tocar TLS
// (errno, canario de pila...). Solo redirige el PC a pb_fault_landing, que lo restaura todo.
__attribute__((no_stack_protector)) static void on_fault(int sig, siginfo_t* si, void* ctx) {
    (void)sig;
    (void)si;
    ((ucontext_t*)ctx)->uc_mcontext.pc = (uint64_t)(uintptr_t)pb_fault_landing;
}

int main(int argc, char** argv) {
    if (argc != 3) { fprintf(stderr, "uso: %s vectors.bin salida.bin\n", argv[0]); return 2; }
    FILE* f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    char magic[4];
    uint32_t n, wsize, pad;
    uint64_t win;
    if (fread(magic, 4, 1, f) != 1 || memcmp(magic, "FZ2", 4) || fread(&n, 4, 1, f) != 1 || fread(&win, 8, 1, f) != 1 ||
        fread(&wsize, 4, 1, f) != 1 || fread(&pad, 4, 1, f) != 1) {
        fprintf(stderr, "formato desconocido\n");
        return 2;
    }
    uint8_t* init = malloc(wsize);
    if (fread(init, wsize, 1, f) != 1) { fprintf(stderr, "ventana truncada\n"); return 2; }
    // Ventana de scratch en la MISMA dirección que en Unicorn y en el host.
    uint8_t* W = mmap((void*)(uintptr_t)win, wsize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (W != (uint8_t*)(uintptr_t)win) { perror("mmap ventana"); return 2; }

    stack_t ss = {.ss_sp = malloc(1 << 16), .ss_size = 1 << 16};
    sigaltstack(&ss, NULL);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);

    FILE* o = fopen(argv[2], "wb");
    if (!o) { perror(argv[2]); return 2; }
    fwrite("FZR", 4, 1, o);
    fwrite(&n, 4, 1, o);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    uint32_t done = 0, faults = 0, skipped = 0;
    for (uint32_t k = 0; k < n; k++) {
        Vec v;
        if (fread(&v, sizeof v, 1, f) != 1) { fprintf(stderr, "vectores truncados en %u\n", k); return 2; }
        Rec r;
        memset(&r, 0, sizeof r);
        if (v.id >= pb_stub_count || !pb_stub_table[v.id]) {
            r.fault = 2;   // p. ej. adr/adrp: dependen de la dirección, que aquí es otra
            skipped++;
        } else {
            memcpy(W, init, wsize);
            r.fault = (uint32_t)pb_run(&v.in, &r.st, pb_stub_table[v.id]);
            faults += r.fault;
            if (!r.fault)
                for (uint32_t i = 0; i < wsize; i += 16)
                    if (memcmp(W + i, init + i, 16)) {
                        if (r.ndirty < 8) { r.ch[r.ndirty].idx = i / 16; memcpy(r.ch[r.ndirty].b, W + i, 16); }
                        r.ndirty++;
                    }
            done++;
        }
        fwrite(&r, sizeof r, 1, o);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    fclose(o);
    printf("pb3fuzz: %u vectores, %u ejecutados (%u con excepción), %u omitidos; %.2f s\n", n, done, faults, skipped,
           (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9);
    return 0;
}
