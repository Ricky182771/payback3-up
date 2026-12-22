// guest_args.hpp — lectura de argumentos del ABI AArch64 desde un Ctx (M2, separado en M3 para
// compartirlo con el oráculo del teléfono, donde el Ctx es una foto de los registros nativos).
#pragma once

#include <cstdint>
#include <string>

#include "recomp_rt.hpp"

namespace rt {

// Argumentos variádicos AArch64 (AAPCS64, no Apple). Dos orígenes:
//   * llamada variádica: siguen en los registros libres (x para enteros, v para coma flotante)
//     y luego en la pila en orden (stack = sp en la entrada);
//   * va_list (vfprintf, vasprintf, CallXMethodV...): struct de 32 bytes
//       { void* __stack; void* __gr_top; void* __vr_top; int __gr_offs; int __vr_offs; }
//     con __gr_offs/__vr_offs negativos mientras quedan registros guardados.
struct VarArgs {
    const Ctx* c = nullptr;
    int gp = 0, fp = 0;
    uint64_t stack = 0;
    uint64_t va = 0;   // != 0: leer de este va_list (y entonces c/gp/fp no se usan)

    static VarArgs from_regs(const Ctx* c, int first_gp, int first_fp = 0) { return {c, first_gp, first_fp, c->sp, 0}; }
    static VarArgs from_va_list(uint64_t va_list_addr) { VarArgs v; v.va = va_list_addr; return v; }

    uint64_t next_int() {
        if (va) {
            int32_t off = ld<int32_t>(va + 24);
            if (off < 0) {
                st<int32_t>(va + 24, off + 8);
                return ld<uint64_t>(ld<uint64_t>(va + 8) + (int64_t)off);
            }
            uint64_t s = ld<uint64_t>(va);
            st<uint64_t>(va, s + 8);
            return ld<uint64_t>(s);
        }
        if (gp < 8) return c->x[gp++];
        uint64_t v = ld<uint64_t>(stack);
        stack += 8;
        return v;
    }
    double next_double() {
        if (va) {
            int32_t off = ld<int32_t>(va + 28);
            if (off < 0) {
                st<int32_t>(va + 28, off + 16);
                return ld<double>(ld<uint64_t>(va + 16) + (int64_t)off);
            }
            uint64_t s = ld<uint64_t>(va);
            st<uint64_t>(va, s + 8);
            return ld<double>(s);
        }
        if (fp < 8) return lane<double>(c->vr[fp++], 0);
        double v = ld<double>(stack);
        stack += 8;
        return v;
    }
};

// Copia de un va_list para leerlo sin consumir el original (la traza lee los argumentos antes
// de que la función real los use).
struct VaListCopy {
    uint8_t b[32];
    explicit VaListCopy(uint64_t va) { for (int i = 0; i < 32; i++) b[i] = ld<uint8_t>(va + i); }
    uint64_t addr() { return reinterpret_cast<uint64_t>(b); }
};

// printf mínimo pero correcto para lo habitual: flags/anchura/precisión/longitud y
// %d %i %u %x %X %o %c %s %p %f %F %e %E %g %G %a %%. Cada especificador se delega en el
// snprintf de la plataforma (glibc en el PC, bionic en el teléfono: dan lo mismo en %f/%g,
// ver la tarea 0 de M3). '*' toma la anchura/precisión de los argumentos.
std::string guest_format(const char* fmt, VarArgs va);

}  // namespace rt
