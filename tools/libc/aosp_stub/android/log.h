// Sustituto mínimo de <android/log.h> (system/logging/liblog) para compilar bionic/libc/async_safe/include/async_safe/log.h
// fuera del árbol de AOSP (M8 2). Esa cabecera solo la incluye; ninguno de los objetos de libbionic registra nada.
#pragma once
typedef enum android_LogPriority { ANDROID_LOG_UNKNOWN = 0, ANDROID_LOG_DEFAULT, ANDROID_LOG_VERBOSE, ANDROID_LOG_DEBUG,
  ANDROID_LOG_INFO, ANDROID_LOG_WARN, ANDROID_LOG_ERROR, ANDROID_LOG_FATAL, ANDROID_LOG_SILENT } android_LogPriority;
