// bionic_glue.c — lo mínimo que falta para enlazar libbionic.so (tarea 1 de M3) sin arrastrar
// todo stdio de libc.a.
//
// wcstod/wcstof/wcstold de bionic (wcstod.cpp) copian la entrada a un búfer ASCII, montan un
// FILE falso que ya contiene TODA la entrada (su _read devuelve 0) y llaman a parsefloat()
// (de vfwscanf). parsefloat solo toca stdio por dos sitios, y con ese FILE ambos son triviales:
//   * __srefill, cuando el búfer se agota: el real no puede leer nada y devuelve EOF;
//   * ungetc, para devolver caracteres que acaba de leer: el real (camino rápido de
//     bionic/libc/stdio/ungetc.c) solo retrocede el puntero del búfer.
//
// Y los cerrojos de gdtoa (ver build_bionic_aosp.sh, objcopy): misc.o llama a bionic_dtoa_lock(&__dtoa_locks[n])
// con n = 0 o 1, dos punteros consecutivos, así que el bit 3 de la dirección dice cuál es.
// Diseño del FILE de bionic en 64 bits: _p (+0), _r (+8), _w (+12), _flags (+16), _file (+20),
// _bf._base (+24).
#include <pthread.h>
#include <stdint.h>

static pthread_mutex_t dtoa_mutex[2] = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER};
int bionic_dtoa_lock(void* slot) { return pthread_mutex_lock(&dtoa_mutex[((uintptr_t)slot >> 3) & 1]); }
int bionic_dtoa_unlock(void* slot) { return pthread_mutex_unlock(&dtoa_mutex[((uintptr_t)slot >> 3) & 1]); }

struct bionic_FILE { unsigned char* p; int r; int w; int flags; int file; unsigned char* bf_base; };

int __srefill(struct bionic_FILE* fp) {
    fp->r = 0;
    return -1;   // EOF
}

// shortcut: solo el camino rápido (devolver el carácter recién leído). Basta para parsefloat
// sobre el FILE de memoria de wcstod; ungetc del juego NO pasa por aquí (es otro import).
int ungetc(int c, struct bionic_FILE* fp) {
    if (c == -1) return -1;
    if (fp->bf_base && fp->p > fp->bf_base && fp->p[-1] == (unsigned char)c) {
        fp->p--;
        fp->r++;
        return c;
    }
    return -1;
}
