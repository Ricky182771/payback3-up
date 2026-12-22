// elf_image.hpp — lector mínimo de ELF64 AArch64 (solo lo que necesita este proyecto).
//
// Lo comparten tres programas:
//   * relocdump  (lista todas las relocaciones),
//   * recomp     (necesita símbolos, PLT y bytes de .text),
//   * runtime    (mapea segmentos y aplica relocaciones).
//
// Es "header-only": todo el código está aquí y se compila dentro de cada programa.
#pragma once

#include <elf.h>        // tipos estándar Elf64_Ehdr, Elf64_Phdr, ... (de glibc)
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace elfimg {

// Etiquetas dinámicas específicas de Android (bionic/linker). No están en el <elf.h> de glibc
// (el de bionic, con el que se compila el oráculo del teléfono, sí las define como macros).
#ifndef DT_ANDROID_REL
constexpr int64_t DT_ANDROID_REL      = 0x6000000f;  // APS2 (formato empaquetado)
constexpr int64_t DT_ANDROID_RELA     = 0x60000011;  // APS2
constexpr int64_t DT_ANDROID_RELR     = 0x6fffe000;  // RELR "pre-estándar" de Android
constexpr int64_t DT_ANDROID_RELRSZ   = 0x6fffe001;
#endif
constexpr int64_t DT_RELR_STD         = 36;          // DT_RELR estándar (glibc nuevo)
constexpr int64_t DT_RELRSZ_STD       = 35;

// Una relocación ya decodificada, venga de RELA, JMPREL o RELR.
struct Reloc {
    std::string table;    // "rela.dyn", "rela.plt" o "relr"
    uint64_t offset = 0;  // dirección virtual (relativa a la base) que se parchea
    uint32_t type = 0;    // R_AARCH64_*  (RELR siempre es RELATIVE)
    uint32_t sym = 0;     // índice en .dynsym (0 = ninguno)
    int64_t addend = 0;   // en RELR el addend implícito es el valor ya guardado en el fichero
};

struct Symbol {
    std::string name;     // nombre sin versión (p. ej. "malloc")
    std::string version;  // "LIBC" si el símbolo importado tiene versión
    uint64_t value = 0;
    uint64_t size = 0;
    uint8_t type = 0;     // STT_FUNC, STT_OBJECT, STT_NOTYPE...
    uint8_t bind = 0;     // STB_GLOBAL, STB_WEAK...
    uint16_t shndx = 0;   // SHN_UNDEF (0) = importado
    bool defined() const { return shndx != SHN_UNDEF; }
};

struct Section {
    std::string name;
    uint64_t addr = 0, offset = 0, size = 0;
    uint32_t type = 0;
    uint64_t flags = 0;
};

inline const char* reloc_type_name(uint32_t t) {
    switch (t) {
        case R_AARCH64_NONE: return "R_AARCH64_NONE";
        case R_AARCH64_ABS64: return "R_AARCH64_ABS64";
        case R_AARCH64_GLOB_DAT: return "R_AARCH64_GLOB_DAT";
        case R_AARCH64_JUMP_SLOT: return "R_AARCH64_JUMP_SLOT";
        case R_AARCH64_RELATIVE: return "R_AARCH64_RELATIVE";
        case R_AARCH64_TLS_DTPMOD: return "R_AARCH64_TLS_DTPMOD64";
        case R_AARCH64_TLS_DTPREL: return "R_AARCH64_TLS_DTPREL64";
        case R_AARCH64_TLS_TPREL: return "R_AARCH64_TLS_TPREL64";
        case R_AARCH64_TLSDESC: return "R_AARCH64_TLSDESC";
        case R_AARCH64_IRELATIVE: return "R_AARCH64_IRELATIVE";
        default: return "R_AARCH64_?";
    }
}

class Image {
public:
    std::vector<uint8_t> file;          // el fichero entero en memoria
    Elf64_Ehdr eh{};
    std::vector<Elf64_Phdr> phdrs;
    std::vector<Section> sections;
    std::vector<Elf64_Dyn> dynamic;
    std::vector<Symbol> dynsyms;
    std::vector<Reloc> relocs;          // todas, en el orden de las tablas

    explicit Image(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) throw std::runtime_error("no se puede abrir " + path);
        file.assign(std::istreambuf_iterator<char>(f), {});
        if (file.size() < sizeof(Elf64_Ehdr)) throw std::runtime_error("fichero demasiado pequeño");
        std::memcpy(&eh, file.data(), sizeof eh);
        if (std::memcmp(eh.e_ident, ELFMAG, SELFMAG) != 0 || eh.e_ident[EI_CLASS] != ELFCLASS64 ||
            eh.e_machine != EM_AARCH64)
            throw std::runtime_error("no es un ELF64 AArch64");
        for (int i = 0; i < eh.e_phnum; i++) phdrs.push_back(read<Elf64_Phdr>(eh.e_phoff + i * sizeof(Elf64_Phdr)));
        parse_sections();
        parse_dynamic();
        parse_dynsym();
        parse_relocs();
    }

    // Lee un valor de tipo T en un desplazamiento del FICHERO.
    template <class T> T read(uint64_t file_off) const {
        if (file_off + sizeof(T) > file.size()) throw std::runtime_error("lectura fuera del fichero");
        T v;
        std::memcpy(&v, file.data() + file_off, sizeof v);
        return v;
    }

    // Traduce una dirección virtual a desplazamiento en el fichero (usando los PT_LOAD).
    // Devuelve false si la dirección cae en .bss (no tiene bytes en el fichero).
    bool vaddr_to_off(uint64_t va, uint64_t& off) const {
        for (auto& p : phdrs)
            if (p.p_type == PT_LOAD && va >= p.p_vaddr && va < p.p_vaddr + p.p_filesz) {
                off = va - p.p_vaddr + p.p_offset;
                return true;
            }
        return false;
    }
    template <class T> T read_va(uint64_t va) const {
        uint64_t off;
        if (!vaddr_to_off(va, off)) throw std::runtime_error("vaddr sin bytes en fichero");
        return read<T>(off);
    }

    const Section* section(const std::string& name) const {
        for (auto& s : sections) if (s.name == name) return &s;
        return nullptr;
    }
    uint64_t dyn(int64_t tag, uint64_t def = 0) const {
        for (auto& d : dynamic) if (d.d_tag == tag) return d.d_un.d_val;
        return def;
    }
    bool has_dyn(int64_t tag) const {
        for (auto& d : dynamic) if (d.d_tag == tag) return true;
        return false;
    }
    // Tamaño total que ocupa la imagen en memoria (hasta el final del último PT_LOAD).
    uint64_t memory_span() const {
        uint64_t end = 0;
        for (auto& p : phdrs) if (p.p_type == PT_LOAD) end = std::max<uint64_t>(end, p.p_vaddr + p.p_memsz);
        return end;
    }

private:
    void parse_sections() {
        if (!eh.e_shoff) return;
        std::vector<Elf64_Shdr> sh;
        for (int i = 0; i < eh.e_shnum; i++) sh.push_back(read<Elf64_Shdr>(eh.e_shoff + i * sizeof(Elf64_Shdr)));
        const auto& strsec = sh.at(eh.e_shstrndx);
        for (auto& s : sh) {
            Section out;
            out.name = reinterpret_cast<const char*>(file.data() + strsec.sh_offset + s.sh_name);
            out.addr = s.sh_addr; out.offset = s.sh_offset; out.size = s.sh_size;
            out.type = s.sh_type; out.flags = s.sh_flags;
            sections.push_back(out);
        }
    }
    void parse_dynamic() {
        for (auto& p : phdrs) {
            if (p.p_type != PT_DYNAMIC) continue;
            for (uint64_t o = p.p_offset; o + sizeof(Elf64_Dyn) <= p.p_offset + p.p_filesz; o += sizeof(Elf64_Dyn)) {
                auto d = read<Elf64_Dyn>(o);
                if (d.d_tag == DT_NULL) break;
                dynamic.push_back(d);
            }
        }
    }
    void parse_dynsym() {
        const Section* ds = section(".dynsym");
        const Section* dstr = section(".dynstr");
        const Section* vs = section(".gnu.version");
        if (!ds || !dstr) throw std::runtime_error("falta .dynsym/.dynstr");
        size_t n = ds->size / sizeof(Elf64_Sym);
        // Versiones (VERNEED): índice de versión -> nombre ("LIBC", ...).
        std::vector<std::string> vername(64);
        if (const Section* vn = section(".gnu.version_r")) {
            uint64_t o = vn->offset;
            while (true) {
                auto need = read<Elf64_Verneed>(o);
                uint64_t ao = o + need.vn_aux;
                for (int i = 0; i < need.vn_cnt; i++) {
                    auto aux = read<Elf64_Vernaux>(ao);
                    if (aux.vna_other < vername.size())
                        vername[aux.vna_other] = reinterpret_cast<const char*>(file.data() + dstr->offset + aux.vna_name);
                    ao += aux.vna_next;
                }
                if (!need.vn_next) break;
                o += need.vn_next;
            }
        }
        for (size_t i = 0; i < n; i++) {
            auto s = read<Elf64_Sym>(ds->offset + i * sizeof(Elf64_Sym));
            Symbol out;
            out.name = reinterpret_cast<const char*>(file.data() + dstr->offset + s.st_name);
            out.value = s.st_value; out.size = s.st_size;
            out.type = ELF64_ST_TYPE(s.st_info); out.bind = ELF64_ST_BIND(s.st_info);
            out.shndx = s.st_shndx;
            if (vs) {
                uint16_t v = read<uint16_t>(vs->offset + i * 2) & 0x7fff;
                if (v >= 2 && v < vername.size()) out.version = vername[v];
            }
            dynsyms.push_back(out);
        }
    }
    void parse_rela_table(const char* name, uint64_t va, uint64_t size) {
        if (!va || !size) return;
        uint64_t off;
        if (!vaddr_to_off(va, off)) throw std::runtime_error("tabla RELA fuera del fichero");
        for (uint64_t i = 0; i < size / sizeof(Elf64_Rela); i++) {
            auto r = read<Elf64_Rela>(off + i * sizeof(Elf64_Rela));
            relocs.push_back({name, r.r_offset, (uint32_t)ELF64_R_TYPE(r.r_info), (uint32_t)ELF64_R_SYM(r.r_info), r.r_addend});
        }
    }
    // RELR: lista compacta de relocaciones RELATIVE.
    //   - entrada par   = dirección; se reloca esa palabra y la "base" pasa a dirección+8.
    //   - entrada impar = bitmap de 63 bits; el bit i (1..63) reloca base + (i-1)*8;
    //                     después la base avanza 63 palabras.
    void parse_relr(uint64_t va, uint64_t size) {
        if (!va || !size) return;
        uint64_t off;
        if (!vaddr_to_off(va, off)) throw std::runtime_error("tabla RELR fuera del fichero");
        uint64_t base = 0;
        for (uint64_t i = 0; i < size / 8; i++) {
            uint64_t e = read<uint64_t>(off + i * 8);
            if ((e & 1) == 0) {
                add_relr(e);
                base = e + 8;
            } else {
                for (int bit = 1; bit < 64; bit++)
                    if (e & (1ull << bit)) add_relr(base + (bit - 1) * 8);
                base += 63 * 8;
            }
        }
    }
    void add_relr(uint64_t where) {
        // El addend implícito es el valor ya escrito en el fichero en esa posición.
        relocs.push_back({"relr", where, R_AARCH64_RELATIVE, 0, (int64_t)read_va<uint64_t>(where)});
    }
    void parse_relocs() {
        if (has_dyn(DT_ANDROID_REL) || has_dyn(DT_ANDROID_RELA))
            // Este .so no usa APS2 (verificado en M1); si otro binario lo usa, hay que implementarlo.
            throw std::runtime_error("relocaciones APS2 (DT_ANDROID_REL[A]) no soportadas");
        parse_rela_table("rela.dyn", dyn(DT_RELA), dyn(DT_RELASZ));
        parse_relr(dyn(DT_ANDROID_RELR) ? dyn(DT_ANDROID_RELR) : dyn(DT_RELR_STD),
                   dyn(DT_ANDROID_RELR) ? dyn(DT_ANDROID_RELRSZ) : dyn(DT_RELRSZ_STD));
        parse_rela_table("rela.plt", dyn(DT_JMPREL), dyn(DT_PLTRELSZ));
    }
};

}  // namespace elfimg
