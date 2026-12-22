// looper.cpp — ALooper falso sobre epoll (compartido PC/teléfono).
//
// Semántica de android::Looper que usa el glue de GameActivity:
//   * ALooper_prepare / ALooper_forThread: un looper por hilo (thread_local);
//   * ALooper_addFd(looper, fd, ident, events, callback, data): con callback, pollOnce lo llama
//     (si devuelve 0 se quita el fd); sin callback, pollOnce devuelve ident con outFd/outEvents/outData;
//   * ALooper_pollOnce(timeout, ...): ALOOPER_POLL_CALLBACK (-2) si solo hubo callbacks,
//     ALOOPER_POLL_TIMEOUT (-3), ALOOPER_POLL_WAKE (-1) o el ident de un fd sin callback.
// Eventos: ALOOPER_EVENT_INPUT 1 / OUTPUT 2 / ERROR 4 / HANGUP 8 <-> EPOLLIN / OUT / ERR / HUP.
#include <sys/epoll.h>
#include <unistd.h>

#include <deque>
#include <map>
#include <mutex>

#include "android.hpp"

namespace rt::android {

namespace {

struct Entry { int ident, events; uint64_t callback, data; };
struct Pending { int ident, fd, events; uint64_t data; };
struct Looper {
    int epfd = -1, wake[2] = {-1, -1};
    std::mutex mu;
    std::map<int, Entry> fds;
    std::deque<Pending> pending;
};
thread_local Looper* t_looper = nullptr;
int g_count = 0;
std::mutex g_mu;

Looper* make_looper() {
    auto* l = new Looper;
    l->epfd = epoll_create1(EPOLL_CLOEXEC);
    if (pipe(l->wake) == 0) {
        epoll_event ev{};
        ev.events = EPOLLIN;
        ev.data.fd = l->wake[0];
        epoll_ctl(l->epfd, EPOLL_CTL_ADD, l->wake[0], &ev);
    }
    std::lock_guard<std::mutex> g(g_mu);
    trace_object(reinterpret_cast<uint64_t>(l), sizeof *l, "ALooper#" + std::to_string(g_count++));
    return l;
}

uint32_t to_epoll(int e) { return (e & 1 ? EPOLLIN : 0) | (e & 2 ? EPOLLOUT : 0) | (e & 4 ? EPOLLERR : 0) | (e & 8 ? EPOLLHUP : 0); }
int from_epoll(uint32_t e) { return (e & EPOLLIN ? 1 : 0) | (e & EPOLLOUT ? 2 : 0) | (e & EPOLLERR ? 4 : 0) | (e & EPOLLHUP ? 8 : 0); }

int poll_once(Ctx* c, Looper* l, int timeout, int* out_fd, int* out_events, uint64_t* out_data) {
    auto give = [&](const Pending& p) {
        if (out_fd) *out_fd = p.fd;
        if (out_events) *out_events = p.events;
        if (out_data) *out_data = p.data;
        return p.ident;
    };
    {
        std::lock_guard<std::mutex> g(l->mu);
        if (!l->pending.empty()) { Pending p = l->pending.front(); l->pending.pop_front(); return give(p); }
    }
    epoll_event evs[16];
    int n = epoll_wait(l->epfd, evs, 16, timeout);
    if (n < 0) return -4;          // ALOOPER_POLL_ERROR
    if (n == 0) return -3;         // ALOOPER_POLL_TIMEOUT
    bool woke = false, callbacks = false;
    for (int i = 0; i < n; i++) {
        int fd = evs[i].data.fd;
        if (fd == l->wake[0]) { char b[16]; while (read(fd, b, sizeof b) == (ssize_t)sizeof b) {} woke = true; continue; }
        Entry e;
        {
            std::lock_guard<std::mutex> g(l->mu);
            auto it = l->fds.find(fd);
            if (it == l->fds.end()) continue;
            e = it->second;
        }
        int ev = from_epoll(evs[i].events);
        if (e.callback) {
            callbacks = true;
            // int callback(int fd, int events, void* data): código del juego.
            int keep = (int)(int32_t)call(c, e.callback, (uint64_t)fd, (uint64_t)ev, e.data);
            if (!keep) {
                std::lock_guard<std::mutex> g(l->mu);
                epoll_ctl(l->epfd, EPOLL_CTL_DEL, fd, nullptr);
                l->fds.erase(fd);
            }
        } else {
            std::lock_guard<std::mutex> g(l->mu);
            l->pending.push_back({e.ident, fd, ev, e.data});
        }
    }
    {
        std::lock_guard<std::mutex> g(l->mu);
        if (!l->pending.empty()) { Pending p = l->pending.front(); l->pending.pop_front(); return give(p); }
    }
    return callbacks ? -2 : woke ? -1 : -3;
}

// ---------------------------------------------------------------- shims
void sh_ALooper_prepare(Ctx* c) {
    if (!t_looper) t_looper = make_looper();
    retp(c, t_looper);
}
void sh_ALooper_forThread(Ctx* c) { retp(c, t_looper); }
void sh_ALooper_acquire(Ctx* c) { ret(c, 0); }
void sh_ALooper_release(Ctx* c) { ret(c, 0); }
void sh_ALooper_wake(Ctx* c) {
    Looper* l = P<Looper>(c, 0);
    char b = 1;
    if (write(l->wake[1], &b, 1) < 0) {}
    ret(c, 0);
}
// int ALooper_addFd(ALooper*, int fd, int ident, int events, ALooper_callbackFunc callback, void* data)
void sh_ALooper_addFd(Ctx* c) {
    Looper* l = P<Looper>(c, 0);
    int fd = (int)X(c, 1);
    Entry e{(int)X(c, 2), (int)X(c, 3), X(c, 4), X(c, 5)};
    epoll_event ev{};
    ev.events = to_epoll(e.events);
    ev.data.fd = fd;
    std::lock_guard<std::mutex> g(l->mu);
    int op = l->fds.count(fd) ? EPOLL_CTL_MOD : EPOLL_CTL_ADD;
    if (epoll_ctl(l->epfd, op, fd, &ev) != 0) { ret(c, (uint32_t)-1); return; }
    l->fds[fd] = e;
    ret(c, 1);
}
void sh_ALooper_removeFd(Ctx* c) {
    Looper* l = P<Looper>(c, 0);
    int fd = (int)X(c, 1);
    std::lock_guard<std::mutex> g(l->mu);
    if (!l->fds.erase(fd)) { ret(c, 0); return; }
    epoll_ctl(l->epfd, EPOLL_CTL_DEL, fd, nullptr);
    ret(c, 1);
}
// int ALooper_pollOnce(int timeoutMillis, int* outFd, int* outEvents, void** outData)
void sh_ALooper_pollOnce(Ctx* c) {
    if (!t_looper) { ret(c, (uint32_t)-4); return; }
    uint64_t data = 0;
    int r = poll_once(c, t_looper, (int)X(c, 0), P<int>(c, 1), P<int>(c, 2), &data);
    if (r >= 0 && X(c, 3)) st<uint64_t>(X(c, 3), data);
    ret(c, (uint32_t)r);
}

}  // namespace

void looper_prepare_main() {
    if (!t_looper) t_looper = make_looper();
}
// Desde el driver (sin marco del invitado activo en este hilo): thread_ctx() es correcto aquí.
int looper_poll(int timeout_ms) { return t_looper ? poll_once(thread_ctx(), t_looper, timeout_ms, nullptr, nullptr, nullptr) : -4; }

Shim find_looper_shim(const std::string& n) {
#define E(x) if (n == #x) return sh_##x
    E(ALooper_prepare); E(ALooper_forThread); E(ALooper_acquire); E(ALooper_release); E(ALooper_wake); E(ALooper_addFd);
    E(ALooper_removeFd); E(ALooper_pollOnce);
#undef E
    return nullptr;
}

}  // namespace rt::android
