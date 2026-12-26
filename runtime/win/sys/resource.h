// sys/resource.h — declaración mínima de setpriority para los shims.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define PRIO_PROCESS 0
#define PRIO_PGRP 1
#define PRIO_USER 2

int setpriority(int which, unsigned int who, int prio);

#ifdef __cplusplus
}
#endif
