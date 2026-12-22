// recomp --count (M3, tarea 6): cada función recompilada cuenta sus ejecuciones. El contador es
// un static local: su constructor (una vez, en la primera ejecución) lo encadena en una lista,
// así que la lista es la cobertura y los contadores dan hot.txt. rt::write_counts() la vuelca.
// Va aparte de recomp_rt.hpp para que los builds sin --count no se recompilen al cambiarlo.
#pragma once
#include <atomic>
#include <cstdint>

namespace rt {
struct FnCounter {
    uint64_t addr;   // relativa al .so
    std::atomic<uint64_t> n{0};
    FnCounter* next;
    explicit FnCounter(uint64_t a);
};
void write_counts(const char* path);
}  // namespace rt

#define RT_COUNT(a) do { static ::rt::FnCounter rt_k_(a); rt_k_.n.fetch_add(1, std::memory_order_relaxed); } while (0)
