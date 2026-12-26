// sys/ioctl.h — declaración mínima de ioctl para los shims.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

int ioctl(int fd, unsigned long request, ...);

#ifdef __cplusplus
}
#endif
