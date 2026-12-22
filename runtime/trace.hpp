// trace.hpp — traza de imports común a las dos bandas (M3, tareas 2 y 5).
//
// Cada llamada del código del juego a un import (libc, libm, Android, JNI, Vulkan) produce una
// línea en la traza de su HILO LÓGICO:
//     nombre(arg, arg, ...) = retorno
// con los argumentos resumidos según la firma del NDK (runtime/sigs.inc, tools/py/sigs.py):
//   * enteros en decimal; float/double en hexadecimal exacto (%a);
//   * cadenas por contenido (con las rutas de datos sustituidas por $DATA, $EXT...);
//   * punteros normalizados para que sean iguales en el PC y en el teléfono:
//       img+0x...      dentro de libpayback3.so
//       hT0.1#5+0x10   5.º bloque de heap pedido por el hilo T0.1, más desplazamiento
//       obj:NOMBRE+0x  objeto falso registrado (JNIEnv, ANativeWindow, AAsset#3...)
//       fn:NOMBRE      handle de un import
//       stk / ext      pila del hilo / cualquier otra cosa
// Los hilos lógicos se numeran por orden de creación en su padre (T0, T0.1, T0.2, T0.1.1...),
// no por tid, así que las dos bandas los llaman igual aunque se planifiquen distinto.
//
// Las funciones de mucho volumen y resultado determinista (memcpy, strlen, libm...) no escriben
// una línea por llamada: se cuentan y se acumula un hash de sus líneas, que va al resumen del
// final del hilo. Las de tiempo (clock_gettime...) se registran sin su resultado.
#pragma once

#include <cstdint>
#include <string>

#include "recomp_rt.hpp"

namespace rt {

struct Sig { const char* name; const char* ret; const char* args; int variadic; int fmt; };
const Sig* find_sig(const std::string& name);   // nullptr si no hay firma

// Activa la traza. Las rutas que empiezan por un prefijo registrado se escriben con su alias.
void trace_start(const std::string& out_dir);
void trace_path_alias(const std::string& prefix, const std::string& alias);
void trace_image(uint64_t base, uint64_t size);   // rango de libpayback3.so
bool trace_on();

// Hilos lógicos. La raíz es "T0". trace_child() lo llama el hilo padre al crear un hilo (da el
// nombre del hijo); el hijo llama a trace_set_thread() al empezar. Pila del hilo (para "stk").
std::string trace_child();
void trace_set_thread(const std::string& name, uint64_t stack_lo, uint64_t stack_hi);
const std::string& trace_thread();

// Objetos falsos con nombre (para normalizar punteros a ellos).
void trace_object(uint64_t addr, uint64_t size, const std::string& name);
// Nombre de un handle o trampolín de import (lo da cada banda).
extern const std::string* (*g_trace_handle_name)(uint64_t addr);

// Línea libre en la traza del hilo actual (eventos del ciclo de vida, del driver...).
void trace_note(const std::string& line);
// Escribe las trazas de todos los hilos en el directorio de salida (out_dir/<hilo>.txt).
void trace_flush_all(const char* why);

// Una llamada a un import: antes (argumentos) y después (retorno). En el PC se usa como RAII
// alrededor del shim; en el teléfono, el trampolín llama a pre/post con una foto de los registros.
struct TraceScope {
    Ctx* c;
    const Sig* sig = nullptr;
    const char* name;
    std::string args;
    uint64_t a[4] = {};   // x0..x3 antes de la llamada (tamaños de malloc, búferes de read...)
    int depth = 0;
    bool active = false;
    TraceScope(Ctx* c, const char* name);
    ~TraceScope();
    bool nondet() const;
};
void* trace_pre(Ctx* c, const char* name);    // devuelve un TraceScope* (o nullptr)
void trace_post(void* scope, Ctx* c);         // c->x[0] / c->vr[0] = retorno

// Texto normalizado de un valor (lo usan también el volcado de VkInstanceCreateInfo y el driver).
std::string trace_ptr(uint64_t p);
std::string trace_str(uint64_t p);
std::string trace_alias(const std::string& path);   // ruta con su alias ($DATA, $EXT...)

}  // namespace rt
