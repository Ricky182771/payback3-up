// sync.cpp — mutex, condvar, rwlock y semáforos del invitado (tarea 3 de M3).
//
// pthread_mutex_t / pthread_cond_t / pthread_rwlock_t de bionic arm64 miden lo mismo que los de
// glibc x86-64 (40 / 48 / 56 bytes, comprobado con static_assert), así que se usa LA MEMORIA DEL
// INVITADO directamente como objeto de glibc. Ventajas frente a la tabla de M2:
//   * un mutex en memoria liberada y reutilizada empieza limpio (en la tabla seguía bloqueado);
//   * se respeta el tipo (normal / recursivo / errorcheck), con su trylock y sus errores;
//   * pthread_cond_wait funciona con el propio mutex del invitado.
//
// Inicializadores estáticos de bionic (bionic/libc/include/pthread.h):
//   PTHREAD_MUTEX_INITIALIZER              { 0 }           -> en glibc, todo a cero = normal: válido tal cual
//   PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP { 1 << 14 }     -> hay que convertirlo
//   PTHREAD_ERRORCHECK_MUTEX_INITIALIZER_NP{ 2 << 14 }     -> hay que convertirlo
//   PTHREAD_COND_INITIALIZER / PTHREAD_RWLOCK_INITIALIZER  todo a cero, igual que en glibc.
// Un mutex de glibc de tipo normal/recursivo/errorcheck solo tiene 0, 1 o 2 en su primera palabra
// (__lock), así que 0x4000 / 0x8000 con el resto a cero solo puede ser el inicializador de bionic:
// se convierte en el primer uso (fijando __kind ANTES de poner __lock a 0, bajo un cerrojo global
// que solo se toma en ese caso).
//
// pthread_mutexattr_t y pthread_condattr_t de bionic son un long; se interpretan con su formato
// (tipo en los bits 0-3; reloj en el bit 1) y se traducen a atributos de glibc en el init.
// sem_t de bionic mide 16 bytes y el de glibc 32: los semáforos van en una tabla aparte, que
// sem_init recrea (así una dirección reutilizada empieza de nuevo).
//
// En las comparaciones con el oráculo (test_init) esos bytes cambian de formato: sync_objects()
// da la lista de objetos tocados para enmascararlos.
#include <pthread.h>
#include <semaphore.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

#include "rt_host.hpp"

static_assert(sizeof(pthread_mutex_t) == 40 && sizeof(pthread_cond_t) == 48 && sizeof(pthread_rwlock_t) == 56,
              "glibc x86-64: los tamaños de bionic arm64");

namespace rt {

namespace {

std::mutex g_conv_mu;   // solo para convertir inicializadores estáticos
std::mutex g_objs_mu;
std::map<uint64_t, uint32_t> g_objs;   // dirección -> tamaño (para enmascarar en el oráculo)

void note(uint64_t a, uint32_t size) {
    std::lock_guard<std::mutex> l(g_objs_mu);
    g_objs[a] = size;
}

pthread_mutex_t* guest_mutex(uint64_t a) {
    auto* w = reinterpret_cast<uint32_t*>(a);
    uint32_t w0 = __atomic_load_n(w, __ATOMIC_ACQUIRE);
    if ((w0 == 0x4000 || w0 == 0x8000)) {
        std::lock_guard<std::mutex> l(g_conv_mu);
        w0 = __atomic_load_n(w, __ATOMIC_ACQUIRE);
        bool rest_zero = true;
        for (int i = 1; i < 10; i++) rest_zero &= w[i] == 0;
        if ((w0 == 0x4000 || w0 == 0x8000) && rest_zero) {
            // glibc x86-64: int __lock (+0), unsigned __count, int __owner, unsigned __nusers, int __kind (+16)
            __atomic_store_n(&w[4], w0 == 0x4000 ? (uint32_t)PTHREAD_MUTEX_RECURSIVE : (uint32_t)PTHREAD_MUTEX_ERRORCHECK, __ATOMIC_RELAXED);
            __atomic_store_n(&w[0], 0u, __ATOMIC_RELEASE);
        }
    }
    note(a, 40);
    return reinterpret_cast<pthread_mutex_t*>(a);
}

uint64_t X(Ctx* c, int i) { return c->x[i]; }
void ret(Ctx* c, uint64_t v) { c->x[0] = v; }

// ---------------------------------------------------------------- mutex
void sh_pthread_mutexattr_init(Ctx* c) { st<int64_t>(X(c, 0), 0); ret(c, 0); }   // PTHREAD_MUTEX_DEFAULT, privado
void sh_pthread_mutexattr_destroy(Ctx* c) { st<int64_t>(X(c, 0), -1); ret(c, 0); }
void sh_pthread_mutexattr_settype(Ctx* c) {
    int64_t t = (int32_t)X(c, 1);
    if (t < 0 || t > 2) { ret(c, EINVAL); return; }
    st<int64_t>(X(c, 0), (ld<int64_t>(X(c, 0)) & ~0xfll) | t);
    ret(c, 0);
}
void sh_pthread_mutexattr_gettype(Ctx* c) { st<int32_t>(X(c, 1), (int32_t)(ld<int64_t>(X(c, 0)) & 0xf)); ret(c, 0); }
void sh_pthread_mutex_init(Ctx* c) {
    int type = X(c, 1) ? (int)(ld<int64_t>(X(c, 1)) & 0xf) : PTHREAD_MUTEX_NORMAL;
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, type);   // bionic y glibc: NORMAL 0, RECURSIVE 1, ERRORCHECK 2
    note(X(c, 0), 40);
    ret(c, (uint32_t)pthread_mutex_init(reinterpret_cast<pthread_mutex_t*>(X(c, 0)), &a));
    pthread_mutexattr_destroy(&a);
}
void sh_pthread_mutex_destroy(Ctx* c) { ret(c, (uint32_t)pthread_mutex_destroy(guest_mutex(X(c, 0)))); }
void sh_pthread_mutex_lock(Ctx* c) { ret(c, (uint32_t)pthread_mutex_lock(guest_mutex(X(c, 0)))); }
void sh_pthread_mutex_unlock(Ctx* c) { ret(c, (uint32_t)pthread_mutex_unlock(guest_mutex(X(c, 0)))); }
void sh_pthread_mutex_trylock(Ctx* c) { ret(c, (uint32_t)pthread_mutex_trylock(guest_mutex(X(c, 0)))); }

// ---------------------------------------------------------------- condvar
// bionic: condattr = long; bit 0 compartido, bit 1 reloj (0 REALTIME, 1 MONOTONIC).
void sh_pthread_condattr_init(Ctx* c) { st<int64_t>(X(c, 0), 0); ret(c, 0); }
void sh_pthread_condattr_destroy(Ctx* c) { st<int64_t>(X(c, 0), 0xdead); ret(c, 0); }
void sh_pthread_condattr_setclock(Ctx* c) {
    int64_t clk = (int32_t)X(c, 1);
    if (clk != CLOCK_REALTIME && clk != CLOCK_MONOTONIC) { ret(c, EINVAL); return; }
    st<int64_t>(X(c, 0), (ld<int64_t>(X(c, 0)) & ~2ll) | (clk << 1));
    ret(c, 0);
}
void sh_pthread_cond_init(Ctx* c) {
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    if (X(c, 1)) pthread_condattr_setclock(&a, (ld<int64_t>(X(c, 1)) >> 1) & 1 ? CLOCK_MONOTONIC : CLOCK_REALTIME);
    note(X(c, 0), 48);
    ret(c, (uint32_t)pthread_cond_init(reinterpret_cast<pthread_cond_t*>(X(c, 0)), &a));
    pthread_condattr_destroy(&a);
}
pthread_cond_t* guest_cond(uint64_t a) { note(a, 48); return reinterpret_cast<pthread_cond_t*>(a); }
void sh_pthread_cond_destroy(Ctx* c) { ret(c, (uint32_t)pthread_cond_destroy(guest_cond(X(c, 0)))); }
void sh_pthread_cond_signal(Ctx* c) { ret(c, (uint32_t)pthread_cond_signal(guest_cond(X(c, 0)))); }
void sh_pthread_cond_broadcast(Ctx* c) { ret(c, (uint32_t)pthread_cond_broadcast(guest_cond(X(c, 0)))); }
void sh_pthread_cond_wait(Ctx* c) { ret(c, (uint32_t)pthread_cond_wait(guest_cond(X(c, 0)), guest_mutex(X(c, 1)))); }
// struct timespec: { long tv_sec; long tv_nsec; } igual en las dos.
void sh_pthread_cond_timedwait(Ctx* c) {
    ret(c, (uint32_t)pthread_cond_timedwait(guest_cond(X(c, 0)), guest_mutex(X(c, 1)), reinterpret_cast<const timespec*>(X(c, 2))));
}

// ---------------------------------------------------------------- rwlock (el juego solo usa el inicializador estático)
pthread_rwlock_t* guest_rw(uint64_t a) { note(a, 56); return reinterpret_cast<pthread_rwlock_t*>(a); }
void sh_pthread_rwlock_rdlock(Ctx* c) { ret(c, (uint32_t)pthread_rwlock_rdlock(guest_rw(X(c, 0)))); }
void sh_pthread_rwlock_wrlock(Ctx* c) { ret(c, (uint32_t)pthread_rwlock_wrlock(guest_rw(X(c, 0)))); }
void sh_pthread_rwlock_unlock(Ctx* c) { ret(c, (uint32_t)pthread_rwlock_unlock(guest_rw(X(c, 0)))); }

// ---------------------------------------------------------------- semáforos (tabla aparte)
std::mutex g_sem_mu;
std::map<uint64_t, sem_t*> g_sems;
sem_t* guest_sem(uint64_t a) {
    std::lock_guard<std::mutex> l(g_sem_mu);
    sem_t*& s = g_sems[a];
    if (!s) { s = new sem_t; sem_init(s, 0, 0); }
    return s;
}
void sh_sem_init(Ctx* c) {
    std::lock_guard<std::mutex> l(g_sem_mu);
    sem_t*& s = g_sems[X(c, 0)];
    if (!s) s = new sem_t;
    else sem_destroy(s);
    ret(c, (uint32_t)sem_init(s, 0, (unsigned)X(c, 2)));
}
void sh_sem_post(Ctx* c) { ret(c, (uint32_t)sem_post(guest_sem(X(c, 0)))); }
void sh_sem_wait(Ctx* c) {
    int r;
    while ((r = sem_wait(guest_sem(X(c, 0)))) != 0 && errno == EINTR) {}
    ret(c, (uint32_t)r);
}

}  // namespace

std::vector<std::pair<uint64_t, uint32_t>> sync_objects() {
    std::lock_guard<std::mutex> l(g_objs_mu);
    return {g_objs.begin(), g_objs.end()};
}

Shim find_sync_shim(const std::string& name) {
#define E(n) if (name == #n) return sh_##n
    E(pthread_mutexattr_init); E(pthread_mutexattr_destroy); E(pthread_mutexattr_settype); E(pthread_mutexattr_gettype);
    E(pthread_mutex_init); E(pthread_mutex_destroy); E(pthread_mutex_lock); E(pthread_mutex_unlock); E(pthread_mutex_trylock);
    E(pthread_condattr_init); E(pthread_condattr_destroy); E(pthread_condattr_setclock); E(pthread_cond_init);
    E(pthread_cond_destroy); E(pthread_cond_signal); E(pthread_cond_broadcast); E(pthread_cond_wait); E(pthread_cond_timedwait);
    E(pthread_rwlock_rdlock); E(pthread_rwlock_wrlock); E(pthread_rwlock_unlock); E(sem_init); E(sem_post); E(sem_wait);
#undef E
    return nullptr;
}

}  // namespace rt
