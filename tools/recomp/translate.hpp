// translate.hpp — traducción de UNA instrucción AArch64 a sentencias C++.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "operands.hpp"

namespace recomp {

// Lo que el traductor necesita saber del resto del programa.
struct Env {
    std::function<bool(uint64_t)> in_function;         // ¿destino dentro de la función actual? -> goto
    std::function<bool(uint64_t)> is_entry;            // ¿es la entrada de una función conocida?
    std::function<int(uint64_t)> plt_import;           // índice de import si es un stub PLT, si no -1
    std::function<void(uint64_t)> need_entry;          // pide crear una entrada secundaria en esa dirección
    std::function<uint64_t(uint64_t)> canon;           // opcional: stub PLT de un símbolo propio -> la función
    std::function<const std::vector<uint64_t>*(uint64_t)> switch_targets;  // destinos de "br" conocidos
    // Modo de los accesos a memoria normales (ldr/str/ld1...; ver rt::M_* en recomp_rt.hpp):
    // 0 plain (memcpy), 1 volatile, 2 relaxed (por defecto: el seguro), 3 híbrido (relaxed solo
    // en los loads de bucles sin stores ni llamadas, que es donde están los spin-wait; resto plain).
    int mem_mode = 2;
    std::function<bool(uint64_t)> in_spin_loop;          // solo para el modo híbrido
};

struct Insn {
    uint64_t addr;
    uint32_t word;
    std::string mnem, ops;
};

struct Result {
    bool ok = false;
    std::string code;     // C++ generado (si ok) o motivo (si no)
    // Clasificación, útil para elegir instrucciones del fuzz por instrucción:
    bool branch = false;  // modifica el flujo (b, bl, ret, cbz...)
    bool mem = false;     // accede a memoria
    bool pcrel = false;   // depende de su dirección (adr, adrp, ldr literal)
    bool system = false;  // mrs/msr/barreras/hints/trap
};

Result translate(const Insn& in, Env& env);

}  // namespace recomp
