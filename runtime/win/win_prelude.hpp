// win_prelude.hpp — declaraciones y ajustes comunes al compilar el port en Windows (mingw-w64).
// Se incluye con -include en todos los objetivos (runtime, herramientas y código generado).
#pragma once

#ifndef _WIN32
#error "win_prelude.hpp solo se usa en Windows"
#endif

#ifdef _WIN32
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#endif

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <io.h>

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef O_DIRECTORY
#define O_DIRECTORY 0
#endif
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif
#ifndef O_DIRECT
#define O_DIRECT 0
#endif
#ifndef O_NONBLOCK
#define O_NONBLOCK 0
#endif
#ifndef O_LARGEFILE
#define O_LARGEFILE 0
#endif
#ifndef F_DUPFD_CLOEXEC
#define F_DUPFD_CLOEXEC 1030
#endif
#ifndef F_DUPFD
#define F_DUPFD 0
#endif
#ifndef F_GETFD
#define F_GETFD 1
#endif
#ifndef F_SETFD
#define F_SETFD 2
#endif
#ifndef F_GETFL
#define F_GETFL 3
#endif
#ifndef F_SETFL
#define F_SETFL 4
#endif
#ifndef S_ISLNK
#define S_ISLNK(m) 0
#endif
#ifndef DT_UNKNOWN
#define DT_UNKNOWN 0
#define DT_FIFO 1
#define DT_CHR 2
#define DT_DIR 4
#define DT_BLK 6
#define DT_REG 8
#define DT_LNK 10
#define DT_SOCK 12
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Directorios: bionic/glibc usan mkdir(ruta, modo); en Windows basta con _mkdir(ruta).
static inline int mkdir(const char* path, int) { return ::mkdir(path); }
#ifndef O_BINARY
#define O_BINARY _O_BINARY
#endif
// Carpeta personal: HOME si está, si no USERPROFILE (Windows), si no el directorio actual.
static inline const char* pb3_home_env() {
    const char* h = getenv("HOME");
    if (!h || !*h) h = getenv("USERPROFILE");
    return (h && *h) ? h : ".";
}

int setenv(const char* name, const char* value, int overwrite);
int kill(pid_t pid, int sig);
pid_t gettid(void);
int fsync(int fd);
ssize_t pread(int fd, void* buf, size_t count, off_t offset);
ssize_t pread64(int fd, void* buf, size_t count, off_t offset);
int fcntl(int fd, int cmd, ...);
int ioctl(int fd, unsigned long req, ...);
int setpriority(int which, unsigned int who, int prio);
char* strerror_r(int errnum, char* buf, size_t buflen);
int pipe(int fds[2]);
FILE* fmemopen(void* buf, size_t size, const char* mode);
FILE* open_memstream(char** ptr, size_t* sizeloc);
int posix_memalign(void** memptr, size_t alignment, size_t size);
void* aligned_alloc(size_t alignment, size_t size);
// Libera lo devuelto por aligned_alloc/posix_memalign o, si no lo es, por malloc (CRT).
void win_free(void* p);
void* win_aligned_alloc(size_t alignment, size_t size);
int dl_iterate_phdr(int (*cb)(struct dl_phdr_info*, size_t, void*), void* data);

#ifdef __cplusplus
}
#endif
