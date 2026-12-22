// ndk_headers.h — todas las cabeceras del NDK que declaran funciones que importa el juego.
// tools/py/sigs.py las compila con clang (-ast-dump=json) para sacar las firmas exactas.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wchar.h>
#include <wctype.h>
#include <math.h>
#include <time.h>
#include <sys/time.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <dlfcn.h>
#include <link.h>
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <sched.h>
#include <syslog.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <sys/auxv.h>
#include <sys/system_properties.h>
#include <assert.h>
#include <android/log.h>
#include <android/set_abort_message.h>
#include <android/looper.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <android/configuration.h>
#include <android/sensor.h>
#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>
#include <jni.h>
// Funciones internas de bionic/compilador que el juego importa y no están en cabeceras públicas.
extern "C" {
int* __errno(void);
void __assert2(const char*, int, const char*, const char*);
int __cxa_atexit(void (*)(void*), void*, void*);
void __cxa_finalize(void*);
int __cxa_thread_atexit_impl(void (*)(void*), void*, void*);
void __stack_chk_fail(void);
}
