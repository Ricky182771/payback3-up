// recomp — recompilador estático AArch64 -> C++ (driver).
//
// Uso:
//   recomp SO GEN coverage
//       Traduce TODAS las funciones de GEN/entries.tsv (sin escribir código) y genera
//       GEN/coverage.md con el % de instrucciones/funciones traducibles y los mnemónicos que faltan.
//   recomp SO GEN emit NOMBRE RAIZ...
//       Calcula el cierre de llamadas desde las raíces (dirección hex o nombre exportado) y
//       escribe GEN/recomp/NOMBRE/: funcs_*.cpp, funcs.h, table.cpp, closure.txt, insns.tsv.
//   recomp SO GEN fuzz NOMBRE cases.tsv
//       Una función f_<id>() por caso del fuzz de tools/py/fuzz.py (GEN/recomp/NOMBRE/fuzz_*.cpp).
//   Opción --hot=FICHERO (emit): las funciones listadas (dirección o nombre en la 1.ª columna,
//   p. ej. un closure.txt) van a hot_N.cpp, que CMake compila a -O2; el resto, a funcs_N.cpp.
//   Opción --ns=NOMBRE (emit): todo el código en el espacio de nombres NOMBRE, para enlazar un
//     segundo .so recompilado en el mismo proceso (libbionic, M3); ver funcs.h generado.
//   Opción --mem=plain|volatile|relaxed|hybrid: cómo se traducen ldr/str/ld1... (por defecto
//   relaxed, el seguro para código multihilo; ver rt::M_* en runtime/recomp_rt.hpp).
//
// Entradas: el .so (ELF) y los TSV de tools/py/export_tsv.py (entries.tsv, switches.tsv).
#include <capstone/capstone.h>
#include <cxxabi.h>

#include <algorithm>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "../common/elf_image.hpp"
#include "translate.hpp"

using namespace recomp;
namespace fs = std::filesystem;

namespace {

bool g_count = false;      // --count: cada función cuenta sus ejecuciones (cobertura + hot.txt, M3 tarea 6)
bool g_restrict = false;   // --restrict: "rt::Ctx* __restrict c" (experimento de la tarea 6)
std::string cparam() { return g_restrict ? "rt::Ctx* __restrict c" : "rt::Ctx* c"; }
std::string count_stmt(uint64_t a);   // después de hexs()
struct Hook { std::string name, target, insn; bool used = false; };
std::map<uint64_t, Hook> g_hooks;   // --hooks=FICHERO: llamadas del port dentro del código del juego (hooks.tsv, de target.py)
std::string g_hot_file;   // --hot=FICHERO: funciones que van a hot_N.cpp (se compilan a -O2)
std::string g_ns;
// Nombre de enlazador legible (M4 0c): [<ns>_]g_<dir>[_<nombre>]. El nombre se desenreda (C++) y se
// queda en [A-Za-z0-9_], sin argumentos, como mucho 80 caracteres.
std::string sym_label(uint64_t a, const std::string& name) {
    char hb[32];
    std::snprintf(hb, sizeof hb, "%llx", (unsigned long long)a);
    std::string s = (g_ns.empty() ? "" : g_ns + "_") + "g_" + hb;
    if (name.empty() || name.rfind("FUN_", 0) == 0 || name.rfind("thunk_FUN_", 0) == 0 || name.find('+') != std::string::npos) return s;
    int st = 0;
    char* dm = abi::__cxa_demangle(name.c_str(), nullptr, nullptr, &st);
    std::string n = st == 0 && dm ? dm : name;
    std::free(dm);
    n = n.substr(0, n.find('('));
    std::string out;
    for (char ch : n) {
        char o = std::isalnum((unsigned char)ch) ? ch : '_';
        if (o == '_' && !out.empty() && out.back() == '_') continue;   // "::" -> "_"
        out += o;
    }
    return s + "_" + out.substr(0, 80);
}         // --ns=NOMBRE: todo el código generado va en el espacio de nombres NOMBRE (M3, libbionic)
int g_mem_mode = 2;   // --mem=plain|volatile|relaxed|hybrid (ver Env::mem_mode); por defecto el seguro

std::string hexs(uint64_t v) { char b[32]; std::snprintf(b, sizeof b, "%llx", (unsigned long long)v); return b; }

struct Func {
    uint64_t addr, end;
    std::string name;
    bool secondary = false;  // entrada creada por un salto al medio de otra función
    // Función de nivel superior que contiene esta entrada (0 = ella misma lo es). Las entradas
    // anidadas (Ghidra) y secundarias no se traducen aparte: son un "case" del switch de entrada
    // de su anfitriona (ver cmd_emit), así no se duplica código.
    uint64_t host = 0;
};

// Una instrucción decodificada (o el motivo por el que no se pudo).
struct Decoded {
    Insn in;
    bool valid;
};

class Program {
public:
    elfimg::Image img;
    std::map<uint64_t, Func> funcs;                       // por dirección de entrada
    std::map<uint64_t, std::vector<uint64_t>> switches;   // br -> destinos
    std::map<uint64_t, int> plt_stub;                     // dirección stub PLT -> índice de import
    std::map<uint64_t, uint64_t> plt_local;               // stub PLT de un símbolo DEFINIDO aquí -> su dirección
    std::vector<std::string> imports;                     // índice -> nombre (orden de .rela.plt)
    std::map<uint64_t, uint64_t> reloc_ptr;               // dirección parcheada -> valor (puntero interno)
    csh cs = 0;

    explicit Program(const std::string& so) : img(so) {
        if (cs_open(CS_ARCH_ARM64, CS_MODE_ARM, &cs) != CS_ERR_OK) throw std::runtime_error("cs_open");
        load_plt();
        for (auto& r : img.relocs) {   // punteros a la propia imagen (sirven para el cierre)
            if (r.type == R_AARCH64_RELATIVE) reloc_ptr[r.offset] = (uint64_t)r.addend;
            else if (r.type == R_AARCH64_ABS64 && r.sym && img.dynsyms[r.sym].defined())
                reloc_ptr[r.offset] = img.dynsyms[r.sym].value + (uint64_t)r.addend;
        }
    }

    // Decodifica [a, b) instrucción a instrucción (lo que no decodifica queda como inválido).
    std::vector<Decoded> decode(uint64_t a, uint64_t b) {
        std::vector<Decoded> out;
        uint64_t off;
        if (!img.vaddr_to_off(a, off)) return out;
        const uint8_t* p = img.file.data() + off;
        size_t n = b - a;
        uint64_t pc = a;
        cs_insn* ci = cs_malloc(cs);
        while (n >= 4) {
            uint32_t word;
            std::memcpy(&word, p, 4);
            const uint8_t* q = p;
            size_t m = 4;
            uint64_t addr = pc;
            if (cs_disasm_iter(cs, &q, &m, &addr, ci)) out.push_back({{pc, word, ci->mnemonic, ci->op_str}, true});
            else out.push_back({{pc, word, ".word", hexs(word)}, false});
            p += 4; n -= 4; pc += 4;
        }
        cs_free(ci, 1);
        return out;
    }

    void load_entries(const std::string& path) {
        std::ifstream f(path);
        std::string a, e, name;
        while (f >> a >> e >> name) {
            uint64_t ad = std::stoull(a, nullptr, 16), en = std::stoull(e, nullptr, 16);
            if (plt_stub.count(ad) || plt_local.count(ad)) continue;   // los stubs PLT no se traducen: se llaman como import
            funcs[ad] = {ad, en, name};
        }
        // Una entrada anidada dentro de otra función (categoría "dentro_de_otra_fde" de
        // reconcile.py) puede saltar al resto del cuerpo de la de fuera: se extiende hasta su final.
        uint64_t outer_end = 0;
        int nested = 0;
        for (auto& [ad, F] : funcs) {
            if (ad < outer_end && F.end < outer_end) { F.end = outer_end; nested++; }
            outer_end = std::max(outer_end, F.end);
        }
        if (nested) std::fprintf(stderr, "recomp: %d entradas anidadas extendidas hasta el final de su función\n", nested);
        // Anfitrionas: una entrada que empieza y termina dentro de otra es un alias de esa otra.
        uint64_t top = 0, top_end = 0;
        for (auto& [ad, F] : funcs) {
            if (ad < top_end && F.end <= top_end) F.host = top;
            else { top = ad; top_end = F.end; }
        }
    }
    void load_switches(const std::string& path) {
        std::ifstream f(path);
        std::string br, list;
        while (f >> br >> list) {
            auto& v = switches[std::stoull(br, nullptr, 16)];
            std::stringstream ss(list);
            std::string t;
            while (std::getline(ss, t, ',')) v.push_back(std::stoull(t, nullptr, 16));
        }
    }

    // Función que contiene una dirección. Las entradas pueden anidarse (Ghidra parte a veces
    // una función del FDE en varias), así que se mira hacia atrás hasta encontrar una que la cubra.
    const Func* containing(uint64_t a) const {
        auto it = funcs.upper_bound(a);
        for (int steps = 0; it != funcs.begin() && steps < 256; steps++) {
            --it;
            if (a < it->second.end) return &it->second;
        }
        return nullptr;
    }

    uint64_t resolve_root(const std::string& s) const {
        if (s.rfind("0x", 0) == 0) return std::stoull(s, nullptr, 16);
        for (auto& sym : img.dynsyms) if (sym.defined() && sym.name == s) return sym.value;
        throw std::runtime_error("raíz desconocida: " + s);
    }

private:
    // Cada stub PLT es: adrp x16, PAGE; ldr x17, [x16, #OFF]; add x16, x16, #OFF; br x17
    // La entrada GOT (PAGE+OFF) tiene una relocación JUMP_SLOT que nombra el import.
    uint32_t img_sym_of(uint64_t got) const {
        for (auto& r : img.relocs) if (r.type == R_AARCH64_JUMP_SLOT && r.offset == got) return r.sym;
        return 0;
    }
    void load_plt() {
        std::map<uint64_t, int> got_to_idx;
        for (auto& r : img.relocs)
            if (r.type == R_AARCH64_JUMP_SLOT) {
                got_to_idx[r.offset] = (int)imports.size();
                imports.push_back(img.dynsyms.at(r.sym).name);
            }
        const elfimg::Section* plt = img.section(".plt");
        if (!plt) throw std::runtime_error("sin .plt");
        auto code = decode(plt->addr, plt->addr + plt->size);
        for (size_t i = 0; i + 3 < code.size(); i++) {
            auto& a = code[i].in;
            if (a.mnem != "adrp" || a.ops.rfind("x16, ", 0) != 0) continue;
            auto& l = code[i + 1].in;
            if (l.mnem != "ldr" || l.ops.rfind("x17, [x16", 0) != 0) continue;
            auto ops_a = parse_operands(a.ops), ops_l = parse_operands(l.ops);
            uint64_t got = (uint64_t)ops_a[1].imm + (uint64_t)ops_l[1].disp;
            auto it = got_to_idx.find(got);
            if (it == got_to_idx.end()) continue;
            // Si el símbolo está definido en el propio .so (LzmaDec_DecodeReal_3, __cxa_throw...),
            // el enlazador dinámico lo resuelve a sí mismo: llamamos directamente a la función.
            const auto& sym = img.dynsyms.at(img_sym_of(got));
            if (sym.defined()) plt_local[a.addr] = sym.value;
            else plt_stub[a.addr] = it->second;
        }
    }
};

// ------------------------------------------------------------------ traducción de una función
struct FuncOut {
    std::string code;
    size_t insns = 0, ok = 0;
    std::set<uint64_t> callees;     // bl / b a otras funciones / entradas secundarias
    std::set<uint64_t> addr_refs;   // direcciones calculadas con adrp+add/ldr o adr
    std::vector<std::pair<std::string, std::string>> missing;  // (mnemónico, motivo)
    std::vector<std::tuple<uint64_t, std::string, std::string>> missing_at;  // (dirección, mnemónico, motivo)
    std::vector<std::pair<Insn, Result>> plain;                  // instrucciones aptas para el fuzz
    std::vector<Insn> memi, condbr;                              // de memoria / saltos condicionales (fuzz M2)
};

// extra_entries: entradas secundarias/anidadas que caen dentro de F (reciben etiqueta y un case
// en el switch de entrada).
FuncOut translate_function(Program& P, const Func& F, bool want_code, const std::set<uint64_t>& extra_entries = {}) {
    FuncOut fo;
    auto code = P.decode(F.addr, F.end);
    std::set<uint64_t> labels = extra_entries;
    Env env;
    env.in_function = [&](uint64_t t) {
        bool in = t >= F.addr && t < F.end;
        if (in) labels.insert(t);
        return in;
    };
    env.is_entry = [&](uint64_t t) {
        if (P.funcs.count(t)) { fo.callees.insert(t); return true; }
        return false;
    };
    env.plt_import = [&](uint64_t t) { auto it = P.plt_stub.find(t); return it == P.plt_stub.end() ? -1 : it->second; };
    env.need_entry = [&](uint64_t t) { fo.callees.insert(t); };
    env.canon = [&](uint64_t t) { auto it = P.plt_local.find(t); return it == P.plt_local.end() ? t : it->second; };
    env.switch_targets = [&](uint64_t br) -> const std::vector<uint64_t>* {
        auto it = P.switches.find(br);
        return it == P.switches.end() ? nullptr : &it->second;
    };
    env.mem_mode = g_mem_mode;
    // Modo híbrido: un salto hacia atrás define un bucle [destino, salto]. Si dentro no hay
    // stores ni llamadas, puede ser un spin-wait y sus loads van como relaxed.
    // shortcut: solo bucles de un tramo contiguo; un spin-wait que llama a una función (p. ej.
    // sched_yield) no lo necesita, porque el compilador no puede mover el load a través de la llamada.
    std::vector<std::pair<uint64_t, uint64_t>> spin;
    if (g_mem_mode == 3) {
        auto writes_or_calls = [](const std::string& m) {
            return m.rfind("st", 0) == 0 || m == "bl" || m == "blr" || m.rfind("cas", 0) == 0 || m.rfind("swp", 0) == 0 ||
                   m.rfind("ldadd", 0) == 0 || m.rfind("ldclr", 0) == 0 || m.rfind("ldset", 0) == 0 || m.rfind("ldeor", 0) == 0;
        };
        for (size_t i = 0; i < code.size(); i++) {
            const Insn& in = code[i].in;
            bool cb = in.mnem == "b" || in.mnem.rfind("b.", 0) == 0 || in.mnem == "cbz" || in.mnem == "cbnz" || in.mnem == "tbz" || in.mnem == "tbnz";
            if (!code[i].valid || !cb) continue;
            auto ops = parse_operands(in.ops);
            if (ops.empty() || ops.back().k != Op::IMM) continue;
            uint64_t t = (uint64_t)ops.back().imm;
            if (t > in.addr || t < F.addr) continue;
            bool clean = true;
            for (size_t j = (t - F.addr) / 4; j <= i && clean; j++) clean = code[j].valid && !writes_or_calls(code[j].in.mnem);
            if (clean) spin.push_back({t, in.addr});
        }
    }
    env.in_spin_loop = [&](uint64_t a) {
        for (auto& [lo, hi] : spin) if (a >= lo && a <= hi) return true;
        return false;
    };

    auto hook_code = [&](const Insn& in) -> std::string {
        auto it = g_hooks.find(in.addr);
        if (it == g_hooks.end()) return "";
        Hook& h = it->second;
        std::string act = " {}";
        char word[9];
        std::snprintf(word, sizeof word, "%08x", in.word);
        if (h.insn != word) throw std::runtime_error("enganche " + h.name + ": en 0x" + hexs(in.addr) + " hay " + word + " (" + in.mnem + " " + in.ops + "), no " + h.insn);
        h.used = true;
        if (h.target == "ret") act = " return;";
        else if (h.target != "-") {
            uint64_t t = std::stoull(h.target, nullptr, 16);
            if (!env.in_function(t)) throw std::runtime_error("enganche " + h.name + ": el destino está fuera de la función");
            act = " goto L_" + hexs(t) + ";";
        }
        return "{ extern bool (*hook_" + h.name + ")(rt::Ctx*); if (hook_" + h.name + " && hook_" + h.name + "(c))" + act + " } ";
    };
    std::vector<std::string> lines;
    std::map<int, uint64_t> adrp_val;   // registro -> página cargada por adrp (heurística de referencias)
    bool last_unconditional = false;
    for (auto& d : code) {
        fo.insns++;
        Result r;
        if (d.valid) r = translate(d.in, env);
        else r.code = "no decodifica";
        std::string comment = "/* 0x" + hexs(d.in.addr) + ": " + d.in.mnem + " " + d.in.ops + " */";
        // Los comentarios no pueden contener "*/": el texto de Capstone nunca lo tiene.
        if (r.ok) {
            fo.ok++;
            lines.push_back(comment + " " + hook_code(d.in) + r.code);
            if (!r.branch && !r.mem && !r.system) fo.plain.push_back({d.in, r});
            else if (r.mem && !r.pcrel && d.in.mnem != "prfm" && d.in.mnem != "prfum") fo.memi.push_back(d.in);
            else if (r.branch && (d.in.mnem.rfind("b.", 0) == 0 || d.in.mnem == "cbz" || d.in.mnem == "cbnz" || d.in.mnem == "tbz" || d.in.mnem == "tbnz"))
                fo.condbr.push_back(d.in);
        } else {
            fo.missing.push_back({d.in.mnem, r.code});
            fo.missing_at.push_back({d.in.addr, d.in.mnem, r.code});
            std::string what = d.in.mnem + " " + d.in.ops;
            lines.push_back(comment + " rt::trap(c, rt::g_base + 0x" + hexs(d.in.addr) + "ull, \"" + what + "\");");
        }
        // Heurística de referencias: adrp xN + add/ldr con xN como base, y adr.
        if (d.valid) {
            auto ops = parse_operands(d.in.ops);
            const std::string& m = d.in.mnem;
            if (m == "adrp" && ops.size() == 2) adrp_val[ops[0].r] = (uint64_t)ops[1].imm;
            else if (m == "adr" && ops.size() == 2) fo.addr_refs.insert((uint64_t)ops[1].imm);
            else if (m == "add" && ops.size() == 3 && ops[1].k == Op::REG && ops[2].k == Op::IMM && adrp_val.count(ops[1].r))
                fo.addr_refs.insert(adrp_val[ops[1].r] + (uint64_t)ops[2].imm);
            else if ((m == "ldr" || m == "ldp") && ops.size() >= 2) {
                const Op& mem = ops.back().k == Op::MEM ? ops.back() : ops[ops.size() - 1];
                if (mem.k == Op::MEM && adrp_val.count(mem.sub[0].r)) fo.addr_refs.insert(adrp_val[mem.sub[0].r] + (uint64_t)mem.disp);
                if (ops.size() == 2 && ops[1].k == Op::IMM) fo.addr_refs.insert((uint64_t)ops[1].imm);   // literal
            }
        }
        last_unconditional = d.valid && (d.in.mnem == "b" || d.in.mnem == "br" || d.in.mnem == "ret");
    }
    if (!want_code) return fo;

    std::string s;
    if (extra_entries.empty()) s = "void g_" + hexs(F.addr) + "(" + cparam() + ") {  // " + F.name + "\n" + count_stmt(F.addr) + (g_count ? "\n" : "");
    else {
        // Varias entradas: el cuerpo b_<dir> elige dónde empezar según c->entry, y cada entrada
        // g_<dir> es un envoltorio de una línea que fija c->entry y salta (musttail) al cuerpo.
        // noinline: si el cuerpo se inlinara en cada envoltorio volveríamos a duplicar código.
        std::string b = "b_" + hexs(F.addr);
        s += "[[gnu::noinline]] static void " + b + "(rt::Ctx* c);\n";
        s += "void g_" + hexs(F.addr) + "(" + cparam() + ") {" + count_stmt(F.addr) + " c->entry = 0; [[clang::musttail]] return " + b + "(c); }\n";
        int k = 1;
        for (uint64_t e : extra_entries)
            s += "void g_" + hexs(e) + "(" + cparam() + ") {" + count_stmt(e) + " c->entry = " + std::to_string(k++) + "; [[clang::musttail]] return " + b + "(c); }  // " +
                 P.funcs.at(e).name + "\n";
        s += "static void " + b + "(" + cparam() + ") {  // " + F.name + "\n  switch (c->entry) {";
        k = 1;
        for (uint64_t e : extra_entries) s += " case " + std::to_string(k++) + ": goto L_" + hexs(e) + ";";
        s += " default: break; }\n";
    }
    for (size_t i = 0; i < code.size(); i++) {
        if (labels.count(code[i].in.addr)) s += "L_" + hexs(code[i].in.addr) + ":;\n";
        s += "  " + lines[i] + "\n";
    }
    // Si la última instrucción no es un salto incondicional, el código "cae" al final del
    // cuerpo (típico tras una llamada noreturn). En el binario seguiría la siguiente función:
    // aquí lo tratamos como error para no arrastrar funciones ajenas al cierre.
    if (!last_unconditional) s += "  rt::trap(c, rt::g_base + 0x" + hexs(F.end) + "ull, \"fin de funcion sin salto\");\n";
    s += "}\n";
    fo.code = std::move(s);
    return fo;
}
std::string count_stmt(uint64_t a) { return g_count ? "  RT_COUNT(0x" + hexs(a) + ");" : ""; }

// Crea la entrada secundaria t (dentro de otra función) si no existe.
bool ensure_entry(Program& P, uint64_t t) {
    if (P.funcs.count(t)) return true;
    const Func* host = P.containing(t);
    if (!host) return false;
    while (host->host) host = &P.funcs.at(host->host);   // la anfitriona de nivel superior
    P.funcs[t] = {t, host->end, host->name + "+0x" + hexs(t - host->addr), true, host->addr};
    return true;
}

// ------------------------------------------------------------------ cobertura
int cmd_coverage(Program& P, const std::string& gen) {
    size_t insns = 0, ok = 0, fok = 0, nf = 0;
    std::map<std::string, size_t> miss_mnem;
    std::map<std::string, size_t> miss_reason;
    std::map<std::string, std::string> example;
    // Las entradas anidadas/secundarias comparten instrucciones con su función: cada dirección
    // se cuenta una sola vez (la primera vez que aparece).
    std::set<uint64_t> seen, bad_addr;
    // Formas de instrucción (mnemónico + operandos con los números cambiados por N).
    std::map<std::string, int> shape_count;
    std::set<uint32_t> shape_words;
    std::ofstream shapes(gen + "/insn_shapes.tsv");
    // Para el fuzz de M2: formas de las instrucciones de memoria y de los saltos condicionales.
    std::map<std::string, int> shape_mem, shape_br;
    std::ofstream shapes_mem(gen + "/insn_shapes_mem.tsv"), shapes_br(gen + "/insn_shapes_br.tsv");
    auto shape_of = [](const Insn& in) {   // cada número (decimal) -> "N"
        std::string shape;
        for (char ch : in.mnem + " " + in.ops) {
            bool dig = ch >= '0' && ch <= '9';
            if (!dig) shape += ch;
            else if (shape.empty() || shape.back() != 'N') shape += 'N';
        }
        return shape;
    };
    for (auto& [a, F] : P.funcs) {
        auto fo = translate_function(P, F, false);
        nf++;
        if (fo.missing.empty()) fok++;
        for (auto& [addr, m, why] : fo.missing_at) {
            if (bad_addr.insert(addr).second) {
                miss_mnem[m]++;
                miss_reason[m + ": " + why]++;
                example[m] = "0x" + hexs(addr);
            }
        }
        for (uint64_t x = F.addr; x + 4 <= F.end; x += 4) seen.insert(x);
        for (auto& in : fo.memi)
            if (shape_mem[shape_of(in)]++ < 4 && shape_words.insert(in.word).second)
                shapes_mem << "0x" << hexs(in.addr) << "\t" << hexs(in.word) << "\t" << in.mnem << "\t" << in.ops << "\n";
        for (auto& in : fo.condbr) {   // la forma ignora el destino: solo importa mnemónico + registro/bit
            size_t comma = in.ops.rfind(',');
            std::string sh = shape_of(Insn{0, 0, in.mnem, comma == std::string::npos ? "" : in.ops.substr(0, comma)});
            if (shape_br[sh]++ < 2 && shape_words.insert(in.word).second)
                shapes_br << "0x" << hexs(in.addr) << "\t" << hexs(in.word) << "\t" << in.mnem << "\t" << in.ops << "\n";
        }
        for (auto& [in, r] : fo.plain) {   // muestra para el fuzz: hasta 4 ejemplos por "forma"
            std::string shape = shape_of(in);
            if (shape_count[shape]++ < 4 && shape_words.insert(in.word).second)
                shapes << "0x" << hexs(in.addr) << "\t" << hexs(in.word) << "\t" << in.mnem << "\t" << in.ops << "\n";
        }
    }
    insns = seen.size();
    ok = insns - bad_addr.size();
    auto top = [](const std::map<std::string, size_t>& m, size_t n) {
        std::vector<std::pair<size_t, std::string>> v;
        for (auto& [k, c] : m) v.push_back({c, k});
        std::sort(v.rbegin(), v.rend());
        if (v.size() > n) v.resize(n);
        return v;
    };
    std::ofstream o(gen + "/coverage.md");
    char buf[256];
    o << "# Cobertura del recompilador sobre todo libpayback3.so\n\n";
    std::snprintf(buf, sizeof buf, "- Funciones: %zu, totalmente traducibles: %zu (%.2f %%)\n", nf, fok, 100.0 * fok / nf);
    o << buf;
    std::snprintf(buf, sizeof buf, "- Instrucciones (direcciones únicas): %zu, traducibles: %zu (%.4f %%)\n", insns, ok, 100.0 * ok / insns);
    o << buf;
    o << "- Mnemónicos distintos sin traducir: " << miss_mnem.size() << "\n\n## Top mnemónicos sin traducir\n\n| mnemónico | instrucciones | ejemplo |\n|---|---|---|\n";
    for (auto& [c, k] : top(miss_mnem, 40)) o << "| `" << k << "` | " << c << " | " << example[k] << " |\n";
    o << "\n## Top motivos (mnemónico: motivo)\n\n| motivo | instrucciones |\n|---|---|\n";
    for (auto& [c, k] : top(miss_reason, 60)) o << "| `" << k << "` | " << c << " |\n";
    std::printf("funciones %zu (%.2f%% completas), instrucciones %zu (%.4f%% traducibles), %zu mnemónicos sin traducir; %zu formas de instrucción\n",
                nf, 100.0 * fok / nf, insns, 100.0 * ok / insns, miss_mnem.size(), shape_count.size());
    return 0;
}

// ------------------------------------------------------------------ emisión de un cierre
int cmd_emit(Program& P, const std::string& gen, const std::string& name, const std::vector<std::string>& roots) {
    std::deque<uint64_t> work;
    std::set<uint64_t> done;
    std::vector<std::string> rs = roots;
    if (rs.size() == 1 && rs[0] == "ALL") {   // todo el .so (para comprobar que compila)
        rs.clear();
        for (auto& [a, F] : P.funcs) rs.push_back("0x" + hexs(a));
    }
    for (auto& r : rs) {
        uint64_t a = P.resolve_root(r);
        if (!ensure_entry(P, a)) throw std::runtime_error("raíz fuera de funciones: " + r);
        work.push_back(a);
    }
    std::map<uint64_t, FuncOut> outs;                    // solo funciones de nivel superior
    std::map<uint64_t, std::set<uint64_t>> entries;      // anfitriona -> entradas secundarias/anidadas
    // Punteros a función guardados en datos: se mira la racha contigua de punteros (relocaciones)
    // que empieza EXACTAMENTE en "a" (máx. 8). Profundidad 2: a -> puntero a estructura ->
    // punteros a función (p. ej. el ISzAlloc {Alloc, Free} de LZMA).
    // shortcut: heurística; lo que se escape lo delata rt::dispatch en ejecución ("sin recompilar").
    auto data_refs = [&](uint64_t a, int depth, auto&& self) -> void {
        for (int i = 0; i < 8; i++) {
            auto it = P.reloc_ptr.find(a + 8 * i);
            if (it == P.reloc_ptr.end()) break;
            uint64_t v = it->second;
            if (P.funcs.count(v) && !P.funcs[v].secondary) work.push_back(v);
            else if (depth > 1 && !P.containing(v)) self(v, depth - 1, self);
        }
    };
    while (!work.empty()) {
        uint64_t a = work.front();
        work.pop_front();
        if (done.count(a)) continue;
        if (!ensure_entry(P, a)) { std::fprintf(stderr, "aviso: destino 0x%llx fuera de funciones\n", (unsigned long long)a); continue; }
        done.insert(a);
        uint64_t h = P.funcs.at(a).host;
        if (h) {   // entrada dentro de otra función: se traduce la anfitriona, con un case más
            entries[h].insert(a);
            work.push_back(h);
            continue;
        }
        auto fo = translate_function(P, P.funcs.at(a), false);   // 1.ª pasada: solo el cierre
        for (uint64_t c : fo.callees) work.push_back(c);
        for (uint64_t r : fo.addr_refs) {
            if (P.funcs.count(r) && !P.funcs[r].secondary) work.push_back(r);   // puntero a función
            else if (!P.containing(r)) data_refs(r, 2, data_refs);              // dato: mirar punteros
        }
        outs[a] = std::move(fo);
    }

    fs::path dir = fs::path(gen) / "recomp" / name;
    fs::create_directories(dir);
    for (auto& e : fs::directory_iterator(dir)) fs::remove(e.path());

    // funcs.h: declaraciones de todas las funciones del cierre.
    {
        std::ofstream h(dir / "funcs.h");
        h << "// Generado por tools/recomp a partir de libpayback3.so. NO va a git.\n#pragma once\n#include \"recomp_rt.hpp\"\n#include <cmath>\n#include <cstring>\n";
        // --ns: un segundo .so recompilado en el MISMO proceso (libbionic, tarea 1 de M3). Dentro de
        // NOMBRE, "rt::" encuentra primero NOMBRE::rt, que redefine solo lo propio de cada imagen
        // (base de carga, imports y tablas); el resto (Ctx, ld/st, dispatch...) llega por el using
        // desde ::rt. Así el código traducido es el mismo texto con o sin --ns.
        if (!g_ns.empty())
            h << "namespace " << g_ns << " {\nnamespace rt {\nusing namespace ::rt;\nextern uint64_t g_base;\n"
                 "void call_import(::rt::Ctx* c, uint32_t idx);\n}\n";
        // M4 0c: cada función lleva como símbolo del enlazador g_<dir>_<nombre> (export o assert;
        // las FUN_/thunk_ quedan g_<dir>) para perf y gdb. Es solo la etiqueta asm de la
        // declaración: en C++ se siguen llamando g_<dir> y el dispatch (tabla por dirección) no cambia.
        auto decl = [&](uint64_t a) { h << "void g_" << hexs(a) << "(rt::Ctx* c) __asm__(\"" << sym_label(a, P.funcs.at(a).name) << "\");\n"; };
        for (auto& [a, fo] : outs) decl(a);
        for (auto& [a, es] : entries) for (uint64_t e : es) decl(e);
        if (!g_ns.empty()) h << "}  // namespace " << g_ns << "\n";
    }
    // Funciones calientes (--hot): primera columna de cada línea (dirección o nombre; '#' comenta).
    // Se sube a su anfitriona de nivel superior, que es la unidad que se emite.
    std::set<uint64_t> hot;
    if (!g_hot_file.empty()) {
        std::ifstream hf(g_hot_file);
        if (!hf) throw std::runtime_error("no se puede abrir " + g_hot_file);
        for (std::string line; std::getline(hf, line);) {
            std::string w = line.substr(0, line.find_first_of("\t #"));
            if (w.empty()) continue;
            uint64_t a = P.resolve_root(w);
            if (P.funcs.count(a) && P.funcs.at(a).host) a = P.funcs.at(a).host;
            if (outs.count(a)) hot.insert(a);
        }
    }
    // funcs_N.cpp / hot_N.cpp: ~6000 instrucciones por fichero para compilar en paralelo sin agotar RAM.
    size_t total = 0, ok = 0;
    int n_files = 0;
    std::map<std::string, size_t> miss;
    for (const char* prefix : {"funcs_", "hot_"}) {
        bool want_hot = prefix[0] == 'h';
        int file_no = 0;
        size_t in_file = 0;
        std::ofstream cpp;
        auto open_next = [&] {
            if (cpp.is_open() && !g_ns.empty()) cpp << "}  // namespace " << g_ns << "\n";
            cpp.close();
            cpp.open(dir / (prefix + std::to_string(file_no++) + ".cpp"));
            n_files++;
            cpp << "#include \"funcs.h\"\n" << (g_count ? "#include \"rt_count.hpp\"\n" : "") << "#pragma clang diagnostic ignored \"-Wunused-label\"\n\n";
            if (!g_ns.empty()) cpp << "namespace " << g_ns << " {\n";
            in_file = 0;
        };
        for (auto& [a, fo0] : outs) {
            if (hot.count(a) != want_hot) continue;
            if (!cpp.is_open() || in_file > 6000) open_next();
            // 2.ª pasada: ya se conocen todas las entradas de la función.
            auto it = entries.find(a);
            FuncOut fo = translate_function(P, P.funcs.at(a), true, it == entries.end() ? std::set<uint64_t>{} : it->second);
            cpp << fo.code << "\n";
            in_file += fo.insns;
            total += fo.insns;
            ok += fo.ok;
            for (auto& [m, why] : fo.missing) miss[m + ": " + why]++;
        }
        if (cpp.is_open() && !g_ns.empty()) cpp << "}  // namespace " << g_ns << "\n";
    }
    if (!hot.empty()) std::printf("%s: %zu funciones calientes en hot_*.cpp\n", name.c_str(), hot.size());

    for (auto& [a, h] : g_hooks)
        if (!h.used) throw std::runtime_error("enganche " + h.name + ": 0x" + hexs(a) + " no se ha emitido");

    // table.cpp: tabla de funciones (para dispatch) y nombres de imports (para call_import).
    {
        std::ofstream t(dir / "table.cpp");
        t << "#include \"funcs.h\"\n" << (g_ns.empty() ? "" : "namespace " + g_ns + " {\n") << "namespace rt {\nstruct FnEntry { uint64_t off; GuestFn fn; const char* name; };\n";
        t << "extern const FnEntry g_fn_table[] = {\n";
        size_t n = 0;
        std::set<uint64_t> all;
        for (auto& [a, fo] : outs) all.insert(a);
        for (auto& [a, es] : entries) all.insert(es.begin(), es.end());
        for (uint64_t a : all) {   // con nombre, para los backtraces del invitado (rt::guest_symbol)
            std::string nm = P.funcs.at(a).name;
            for (char& ch : nm) if (ch == '"' || ch == '\\') ch = '_';
            t << "  {0x" << hexs(a) << "ull, g_" << hexs(a) << ", \"" << nm << "\"},\n", n++;
        }
        t << "};\nextern const size_t g_fn_count = " << n << ";\n";
        t << "extern const char* const g_import_names[] = {\n";
        for (auto& n : P.imports) t << "  \"" << n << "\",\n";
        t << "};\nextern const size_t g_import_count = " << P.imports.size() << ";\n}\n" << (g_ns.empty() ? "" : "}\n");
        for (auto& [a, h] : g_hooks) t << "extern bool (*hook_" << h.name << ")(rt::Ctx*);\nbool (*hook_" << h.name << ")(rt::Ctx*) = nullptr;\n";
    }
    // closure.txt: lista legible; insns.tsv: instrucciones sin memoria ni saltos (para el fuzz).
    {
        std::ofstream c(dir / "closure.txt");
        for (auto& [a, fo] : outs) c << "0x" << hexs(a) << "\t" << P.funcs.at(a).name << "\t" << fo.insns << "\t" << fo.ok << "\n";
        std::ofstream it(dir / "insns.tsv");
        std::set<uint32_t> seen;
        for (auto& [a, fo] : outs)
            for (auto& [in, r] : fo.plain)
                if (seen.insert(in.word).second) it << "0x" << hexs(in.addr) << "\t" << hexs(in.word) << "\t" << in.mnem << "\t" << in.ops << "\n";
    }
    size_t n_alias = 0;
    for (auto& [a, es] : entries) n_alias += es.size();
    std::printf("%s: %zu funciones + %zu entradas secundarias/anidadas, %zu instrucciones, %zu traducidas (%.2f %%), %d ficheros\n", name.c_str(), outs.size(), n_alias, total, ok,
                total ? 100.0 * ok / total : 0.0, n_files);
    for (auto& [k, c] : miss) std::printf("  falta %5zu  %s\n", c, k.c_str());
    return miss.empty() ? 0 : 3;
}

// ------------------------------------------------------------------ casos del fuzz (M2)
// recomp SO GEN fuzz NOMBRE cases.tsv : una función f_<id>(c) por caso de tools/py/fuzz.py.
// Un caso son 1..3 instrucciones en la dirección indicada (relativa a g_base). Los saltos
// condicionales apuntan dentro del caso o justo al final, que es una etiqueta + return.
int cmd_fuzz(Program& P, const std::string& gen, const std::string& name, const std::string& list) {
    std::ifstream f(list);
    std::string line;
    fs::path dir = fs::path(gen) / "recomp" / name;
    fs::create_directories(dir);
    for (auto& e : fs::directory_iterator(dir)) fs::remove(e.path());
    // Varios ficheros (~3000 casos cada uno) para compilar en paralelo sin agotar la RAM.
    const char* head = "// Generado por tools/recomp (fuzz) a partir de libpayback3.so. NO va a git.\n"
                       "#include \"rt_host.hpp\"\n#include <cmath>\n#include <cstring>\n#pragma clang diagnostic ignored \"-Wunused-label\"\n";
    std::ofstream o;
    int file_no = 0;
    std::ofstream t(dir / "fuzz_table.cpp");
    t << head << "namespace rt { struct FuzzFn { uint32_t id; GuestFn fn; };\n"
         "// Este conjunto no tiene funciones ni imports: tablas vacías para el runtime.\n"
         "extern const FnEntry g_fn_table[] = {{0, nullptr}}; extern const size_t g_fn_count = 0;\n"
         "extern const char* const g_import_names[] = {\"\"}; extern const size_t g_import_count = 0; }\n";
    std::vector<uint32_t> made;
    size_t bad = 0;
    csh cs = P.cs;
    cs_insn* ci = cs_malloc(cs);
    while (std::getline(f, line)) {
        std::stringstream ss(line);
        std::string id, kind, a, words;
        std::getline(ss, id, '\t'); std::getline(ss, kind, '\t'); std::getline(ss, a, '\t'); std::getline(ss, words, '\t');
        uint64_t addr = std::stoull(a, nullptr, 16);
        std::vector<Insn> code;
        std::stringstream ws(words);
        for (std::string w; std::getline(ws, w, ',');) {
            uint32_t word = (uint32_t)std::stoul(w, nullptr, 16);
            uint64_t pc = addr + 4 * code.size(), pc2 = pc;
            const uint8_t* q = reinterpret_cast<const uint8_t*>(&word);
            size_t m = 4;
            if (cs_disasm_iter(cs, &q, &m, &pc2, ci)) code.push_back({pc, word, ci->mnemonic, ci->op_str});
            else code.push_back({pc, word, ".word", hexs(word)});
        }
        uint64_t end = addr + 4 * code.size();
        std::set<uint64_t> labels;
        Env env;
        env.in_function = [&](uint64_t t) { bool in = t >= addr && t <= end; if (in) labels.insert(t); return in; };
        env.is_entry = [](uint64_t) { return false; };
        env.plt_import = [](uint64_t) { return -1; };
        env.need_entry = [](uint64_t) {};
        env.switch_targets = [](uint64_t) -> const std::vector<uint64_t>* { return nullptr; };
        env.mem_mode = g_mem_mode == 3 ? 2 : g_mem_mode;   // casos sueltos: sin bucles que analizar
        std::vector<std::string> lines;
        bool ok = true;
        for (auto& in : code) {
            Result r = translate(in, env);
            if (!r.ok) { ok = false; break; }
            lines.push_back(r.code);
        }
        if (!ok) { bad++; continue; }
        if (made.size() % 3000 == 0) {
            o.close();
            o.open(dir / ("fuzz_" + std::to_string(file_no++) + ".cpp"));
            o << head;
        }
        o << "void f_" << id << "(rt::Ctx* c) {\n";
        for (size_t i = 0; i < code.size(); i++) {
            if (labels.count(code[i].addr)) o << "L_" << hexs(code[i].addr) << ":;\n";
            o << "  /* " << code[i].mnem << " " << code[i].ops << " */ " << lines[i] << "\n";
        }
        o << "L_" << hexs(end) << ":;\n}\n";
        made.push_back((uint32_t)std::stoul(id));
    }
    cs_free(ci, 1);
    o.close();
    for (uint32_t id : made) t << "void f_" << id << "(rt::Ctx* c);\n";
    t << "namespace rt {\nextern const FuzzFn g_fuzz_table[] = {\n";
    for (uint32_t id : made) t << "  {" << id << ", f_" << id << "},\n";
    t << "};\nextern const size_t g_fuzz_count = " << made.size() << ";\n}\n";
    std::printf("%zu casos traducidos, %zu sin traducir\n", made.size(), bad);
    return bad ? 3 : 0;
}

}  // namespace

void load_hooks(const std::string& path) {
    std::ifstream in(path);
    if (!in) { std::fprintf(stderr, "no se puede abrir %s\n", path.c_str()); std::exit(2); }
    for (std::string l; std::getline(in, l);) {
        if (l.empty() || l[0] == '#') continue;
        std::vector<std::string> f;
        std::stringstream ss(l);
        for (std::string w; std::getline(ss, w, '\t');) f.push_back(w);
        if (f.size() != 4) { std::fprintf(stderr, "%s: línea mal formada: %s\n", path.c_str(), l.c_str()); std::exit(2); }
        g_hooks[std::stoull(f[0], nullptr, 16)] = {f[1], f[2], f[3]};
    }
}

int main(int argc, char** argv) {
    // Opción --mem=MODO en cualquier posición (se quita de argv).
    int k = 1;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a.rfind("--hot=", 0) == 0) g_hot_file = a.substr(6);
        else if (a.rfind("--hooks=", 0) == 0) load_hooks(a.substr(8));
        else if (a == "--count") g_count = true;
        else if (a == "--restrict") g_restrict = true;
        else if (a.rfind("--ns=", 0) == 0) g_ns = a.substr(5);
        else if (a.rfind("--mem=", 0) == 0) {
            static const std::map<std::string, int> modes = {{"plain", 0}, {"volatile", 1}, {"relaxed", 2}, {"hybrid", 3}};
            auto it = modes.find(a.substr(6));
            if (it == modes.end()) { std::fprintf(stderr, "modo de memoria desconocido: %s\n", a.c_str()); return 2; }
            g_mem_mode = it->second;
        } else argv[k++] = argv[i];
    }
    argc = k;
    if (argc < 4) {
        std::fprintf(stderr, "uso: %s [--mem=plain|volatile|relaxed|hybrid] [--hot=FICHERO] [--hooks=FICHERO] [--ns=NOMBRE] [--count] [--restrict] SO GEN coverage | emit NOMBRE RAIZ... | fuzz NOMBRE cases.tsv\n", argv[0]);
        return 2;
    }
    try {
        Program P(argv[1]);
        std::string gen = argv[2], cmd = argv[3];
        P.load_entries(gen + "/entries.tsv");
        P.load_switches(gen + "/switches.tsv");
        if (cmd == "coverage") return cmd_coverage(P, gen);
        if (cmd == "emit" && argc >= 6) return cmd_emit(P, gen, argv[4], std::vector<std::string>(argv + 5, argv + argc));
        if (cmd == "fuzz" && argc == 6) return cmd_fuzz(P, gen, argv[4], argv[5]);
        std::fprintf(stderr, "comando desconocido\n");
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
