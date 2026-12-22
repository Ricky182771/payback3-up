// win_posix.cpp — capa POSIX mínima sobre WinAPI para el port x86-64 Windows.
// Todo lo que el runtime y las herramientas llaman como si fueran libc POSIX (mmap, dlopen,
// pread, pipe, fcntl, kill, setenv...) se implementa aquí sobre WinAPI/UCRT.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "sys/mman.h"
#include "dlfcn.h"
#include "sys/ioctl.h"
#include "sys/resource.h"

#include <stdarg.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <algorithm>
#include <mutex>
#include <string>
#include <unordered_set>

extern "C" void _free_base(void* p);

// ---------------------------------------------------------------- binario por defecto
namespace {
struct BinInit {
    BinInit() {
        _set_fmode(_O_BINARY);
        _tzset();
    }
} g_bin_init;
}  // namespace

// ---------------------------------------------------------------- mmap
extern "C" {

void* mmap(void* addr, size_t len, int prot, int flags, int fd, off_t off) {
    (void)fd;
    (void)off;
    if (len == 0) { errno = EINVAL; return MAP_FAILED; }
    DWORD fl;
    if (prot == PROT_NONE) fl = PAGE_NOACCESS;
    else if (prot & PROT_WRITE) fl = PAGE_READWRITE;
    else if (prot & PROT_EXEC) fl = PAGE_EXECUTE_READ;
    else fl = PAGE_READONLY;
    size_t sz = (len + 4095) & ~(size_t)4095;
    void* p = nullptr;
    if (flags & (MAP_FIXED | MAP_FIXED_NOREPLACE)) {
        p = VirtualAlloc(addr, sz, MEM_RESERVE | MEM_COMMIT, fl);
        if (!p) { errno = EEXIST; return MAP_FAILED; }
        if (p != addr) {
            VirtualFree(p, 0, MEM_RELEASE);
            errno = EEXIST;
            return MAP_FAILED;
        }
    } else {
        p = VirtualAlloc(nullptr, sz, MEM_RESERVE | MEM_COMMIT, fl);
        if (!p) { errno = ENOMEM; return MAP_FAILED; }
    }
    return p;
}

int munmap(void* addr, size_t len) {
    (void)len;
    if (!addr) { errno = EINVAL; return -1; }
    if (!VirtualFree(addr, 0, MEM_RELEASE)) { errno = EINVAL; return -1; }
    return 0;
}

int mprotect(void* addr, size_t len, int prot) {
    DWORD fl;
    if (prot == PROT_NONE) fl = PAGE_NOACCESS;
    else if (prot & PROT_WRITE) fl = PAGE_READWRITE;
    else if (prot & PROT_EXEC) fl = PAGE_EXECUTE_READ;
    else fl = PAGE_READONLY;
    DWORD old;
    size_t sz = (len + 4095) & ~(size_t)4095;
    if (!VirtualProtect(addr, sz, fl, &old)) { errno = EINVAL; return -1; }
    return 0;
}

// ---------------------------------------------------------------- dlfcn
namespace {
thread_local std::string g_dlerr;
HMODULE load_dll(const char* filename) {
    if (!filename || !*filename) return GetModuleHandleA(nullptr);
    std::string n = filename;
    // Nombres del invitado -> DLL real del host.
    auto slash = n.find_last_of("/\\");
    std::string base = slash == std::string::npos ? n : n.substr(slash + 1);
    if (base == "libvulkan.so" || base == "libvulkan.so.1" || base == "vulkan-1.dll") n = "vulkan-1.dll";
    else if (base.find(".so") != std::string::npos && base.find(".dll") == std::string::npos) {
        // libfoo.so[.N] -> libfoo.dll / foo.dll
        std::string stem = base.substr(0, base.find(".so"));
        if (stem.rfind("lib", 0) == 0) n = stem.substr(3) + ".dll";
        else n = stem + ".dll";
    }
    HMODULE h = LoadLibraryA(n.c_str());
    if (!h && n != base) h = LoadLibraryA(base.c_str());
    if (!h) {
        DWORD e = GetLastError();
        char b[128];
        snprintf(b, sizeof b, "no se puede cargar %s (error %lu)", filename, (unsigned long)e);
        g_dlerr = b;
        return nullptr;
    }
    return h;
}
}  // namespace

void* dlopen(const char* filename, int flags) {
    (void)flags;
    HMODULE h = load_dll(filename);
    if (!h) return nullptr;
    g_dlerr.clear();
    return reinterpret_cast<void*>(h);
}

void* dlsym(void* handle, const char* symbol) {
    HMODULE h;
    if (!handle || handle == RTLD_DEFAULT || reinterpret_cast<intptr_t>(handle) == -1) h = GetModuleHandleA(nullptr);
    else h = reinterpret_cast<HMODULE>(handle);
    FARPROC p = GetProcAddress(h, symbol);
    if (!p) {
        // Windows a veces exporta con decoración distinta o en la DLL principal del proceso.
        HMODULE self = GetModuleHandleA(nullptr);
        if (self && self != h) p = GetProcAddress(self, symbol);
    }
    if (!p) g_dlerr = std::string("símbolo no encontrado: ") + symbol;
    return reinterpret_cast<void*>(p);
}

int dlclose(void* handle) {
    if (handle && handle != RTLD_DEFAULT) FreeLibrary(reinterpret_cast<HMODULE>(handle));
    return 0;
}

char* dlerror(void) {
    if (g_dlerr.empty()) return nullptr;
    static thread_local std::string out;
    out = g_dlerr;
    g_dlerr.clear();
    return out.data();
}

// ---------------------------------------------------------------- entorno / proceso
int setenv(const char* name, const char* value, int overwrite) {
    if (!name || !*name) { errno = EINVAL; return -1; }
    if (!overwrite && getenv(name)) return 0;
    if (_putenv_s(name, value ? value : "") != 0) { errno = EINVAL; return -1; }
    if (strcmp(name, "TZ") == 0) _tzset();
    return 0;
}

int kill(pid_t pid, int sig) {
    if (pid <= 0) { errno = EINVAL; return -1; }
    HANDLE h = OpenProcess(sig ? PROCESS_TERMINATE : PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if (!h) { errno = ESRCH; return -1; }
    int r = 0;
    if (sig) {
        if (!TerminateProcess(h, 1)) { errno = EPERM; r = -1; }
    } else {
        DWORD code = 0;
        if (GetExitCodeProcess(h, &code) && code != STILL_ACTIVE) { errno = ESRCH; r = -1; }
    }
    CloseHandle(h);
    return r;
}

pid_t gettid(void) { return (pid_t)GetCurrentThreadId(); }

// ---------------------------------------------------------------- ficheros
int fsync(int fd) {
    if (fd < 0) { errno = EBADF; return -1; }
    return _commit(fd);
}

ssize_t pread(int fd, void* buf, size_t count, off_t offset) {
    static std::mutex mu;
    if (fd < 0) { errno = EBADF; return -1; }
    std::lock_guard<std::mutex> l(mu);
    __int64 cur = _lseeki64(fd, 0, SEEK_CUR);
    if (cur < 0) return -1;
    if (_lseeki64(fd, offset, SEEK_SET) < 0) return -1;
    int r = _read(fd, buf, (unsigned)std::min<size_t>(count, 0x7fffffffu));
    _lseeki64(fd, cur, SEEK_SET);
    return r;
}

ssize_t pread64(int fd, void* buf, size_t count, off_t offset) { return pread(fd, buf, count, offset); }

int pipe(int fds[2]) {
    if (_pipe(fds, 65536, _O_BINARY) != 0) return -1;
    return 0;
}

int fcntl(int fd, int cmd, ...) {
    va_list ap;
    va_start(ap, cmd);
    int arg = va_arg(ap, int);
    va_end(ap);
    switch (cmd) {
        case F_DUPFD:
        case F_DUPFD_CLOEXEC: {
            int n = _dup(fd);
            if (n < 0) return -1;
            return n;
        }
        case F_GETFD: return 0;
        case F_SETFD: return 0;
        case F_GETFL: return _O_BINARY;
        case F_SETFL: return 0;
        default: errno = ENOSYS; return -1;
    }
}

int ioctl(int fd, unsigned long req, ...) {
    (void)fd;
    (void)req;
    errno = ENOTTY;
    return -1;
}

int setpriority(int which, unsigned int who, int prio) {
    (void)which;
    (void)who;
    (void)prio;
    return 0;
}

char* strerror_r(int errnum, char* buf, size_t buflen) {
    if (!buf || buflen == 0) return buf;
    strerror_s(buf, buflen, errnum);
    return buf;
}

FILE* fmemopen(void* buf, size_t size, const char* mode) {
    FILE* f = tmpfile();
    if (!f) return nullptr;
    _setmode(_fileno(f), _O_BINARY);
    bool writing = mode && (strchr(mode, 'w') != nullptr || strchr(mode, 'a') != nullptr);
    if (!writing && buf && size) {
        if (fwrite(buf, 1, size, f) != size) { fclose(f); return nullptr; }
    }
    rewind(f);
    return f;
}

// open_memstream real necesitaría un FILE con callbacks (UCRT no los tiene). El juego no la usa.
FILE* open_memstream(char** ptr, size_t* sizeloc) {
    (void)ptr;
    (void)sizeloc;
    errno = ENOSYS;
    return nullptr;
}

// ---------------------------------------------------------------- memoria alineada
// _aligned_malloc no se puede liberar con free(); se registra lo asignado aquí y win_free()
// decide entre _aligned_free y el free de la CRT.
namespace {
std::mutex g_al_mu;
std::unordered_set<void*>& al_set() {
    static std::unordered_set<void*> s;
    return s;
}
}  // namespace

int posix_memalign(void** memptr, size_t alignment, size_t size) {
    if (!memptr) return EINVAL;
    if (alignment < sizeof(void*) || (alignment & (alignment - 1)) != 0) return EINVAL;
    void* p = _aligned_malloc(size ? size : 1, alignment);
    if (!p) return ENOMEM;
    {
        std::lock_guard<std::mutex> l(g_al_mu);
        al_set().insert(p);
    }
    *memptr = p;
    return 0;
}

void* aligned_alloc(size_t alignment, size_t size) {
    if (alignment < sizeof(void*)) alignment = sizeof(void*);
    void* p = _aligned_malloc(size ? size : 1, alignment);
    if (!p) { errno = ENOMEM; return nullptr; }
    {
        std::lock_guard<std::mutex> l(g_al_mu);
        al_set().insert(p);
    }
    return p;
}

void win_free(void* p) {
    if (!p) return;
    bool aligned = false;
    {
        std::lock_guard<std::mutex> l(g_al_mu);
        auto& s = al_set();
        auto it = s.find(p);
        if (it != s.end()) { s.erase(it); aligned = true; }
    }
    if (aligned) _aligned_free(p);
    else _free_base(p);
}

void* win_aligned_alloc(size_t alignment, size_t size) { return aligned_alloc(alignment, size); }

int dl_iterate_phdr(int (*cb)(struct dl_phdr_info*, size_t, void*), void* data) {
    (void)cb;
    (void)data;
    return 0;
}

}  // extern "C"
