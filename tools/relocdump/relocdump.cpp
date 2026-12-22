// relocdump: imprime TODAS las relocaciones dinámicas (RELA, RELR y JMPREL) en TSV.
// Uso: relocdump libpayback3.so > relocs.tsv
// Columnas: tabla, offset, tipo, símbolo, addend (hex), y para RELR/RELATIVE la sección destino.
#include "../common/elf_image.hpp"
#include <cstdio>
#include <map>

int main(int argc, char** argv) {
    if (argc != 2) { std::fprintf(stderr, "uso: %s fichero.so\n", argv[0]); return 2; }
    try {
        elfimg::Image img(argv[1]);
        // Sección que contiene una dirección (para saber si un puntero apunta a .text, .rodata...).
        auto section_of = [&](uint64_t va) -> std::string {
            for (auto& s : img.sections)
                if ((s.flags & SHF_ALLOC) && va >= s.addr && va < s.addr + s.size) return s.name;
            return "-";
        };
        std::printf("table\toffset\ttype\tsymbol\taddend\ttarget_section\n");
        std::map<std::string, int> count;
        for (auto& r : img.relocs) {
            std::string sym = r.sym ? img.dynsyms.at(r.sym).name : "-";
            if (r.sym && !img.dynsyms[r.sym].version.empty()) sym += "@" + img.dynsyms[r.sym].version;
            std::string target = r.type == R_AARCH64_RELATIVE ? section_of(r.addend) : "-";
            std::printf("%s\t0x%llx\t%s\t%s\t0x%llx\t%s\n", r.table.c_str(), (unsigned long long)r.offset,
                        elfimg::reloc_type_name(r.type), sym.c_str(), (unsigned long long)r.addend, target.c_str());
            count[r.table + " " + elfimg::reloc_type_name(r.type) + (target != "-" ? " -> " + target : "")]++;
        }
        // Resumen por stderr para que no ensucie el TSV.
        for (auto& [k, v] : count) std::fprintf(stderr, "%8d  %s\n", v, k.c_str());
        std::fprintf(stderr, "relr=%s aps2=%s\n",
                     img.has_dyn(elfimg::DT_ANDROID_RELR) ? "DT_ANDROID_RELR" : (img.has_dyn(elfimg::DT_RELR_STD) ? "DT_RELR" : "no"),
                     (img.has_dyn(elfimg::DT_ANDROID_REL) || img.has_dyn(elfimg::DT_ANDROID_RELA)) ? "sí" : "no");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
