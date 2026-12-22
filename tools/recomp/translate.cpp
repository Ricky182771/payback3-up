// translate.cpp — semántica de cada instrucción AArch64 expresada como C++.
//
// Convenciones del código emitido (ver runtime/recomp_rt.hpp):
//   c->x[n], c->sp, c->n/z/c/v, c->vr[n]   estado del invitado
//   rt::ld<T>(a) / rt::st<T>(a, v)          memoria (puntero guest == puntero host)
//   rt::g_base                              base de carga (adr/adrp/literales)
//   g_<hex>(c)                              función recompilada en esa dirección
//   L_<hex>:                                etiqueta de cada instrucción dentro de la función
//
// Si una instrucción (o una forma concreta de ella) no está implementada, translate()
// devuelve ok=false y el generador emite rt::trap() con la dirección y el mnemónico.
#include "translate.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

namespace recomp {
namespace {

using std::string;
using std::to_string;

string hx(uint64_t v) { char b[32]; std::snprintf(b, sizeof b, "0x%llxull", (unsigned long long)v); return b; }
string hxs(uint64_t v) { char b[32]; std::snprintf(b, sizeof b, "%llx", (unsigned long long)v); return b; }
string lbl(uint64_t a) { return "L_" + hxs(a); }
string fname(uint64_t a) { return "g_" + hxs(a); }

struct Unsupported { string why; };
[[noreturn]] void unsupported(const string& why) { throw Unsupported{why}; }

// ------------------------------------------------------------------ registros enteros
string reg64(const Op& o) {          // lectura como 64 bits
    if (o.zr) return "(uint64_t)0";
    if (o.sp) return "c->sp";
    return "c->x[" + to_string(o.r) + "]";
}
string R(const Op& o) {              // lectura con su ancho natural (w -> uint32_t)
    if (o.k != Op::REG || (o.rc != 'x' && o.rc != 'w')) unsupported("se esperaba registro entero: " + o.text);
    return o.is64() ? reg64(o) : "(uint32_t)" + reg64(o);
}
string UT(const Op& o) { return o.is64() ? "uint64_t" : "uint32_t"; }
string STy(const Op& o) { return o.is64() ? "int64_t" : "int32_t"; }
int width(const Op& o) { return o.is64() ? 64 : 32; }
string W(const Op& o, const string& e) {   // escritura (w pone a cero los 32 bits altos)
    if (o.k != Op::REG || (o.rc != 'x' && o.rc != 'w')) unsupported("destino no entero: " + o.text);
    if (o.zr) return "(void)(" + e + ");";
    string dst = o.sp ? "c->sp" : "c->x[" + to_string(o.r) + "]";
    return dst + " = (" + UT(o) + ")(" + e + ");";
}

// Segundo operando con desplazamiento o extensión: "x2, lsl #3", "w2, uxtw #2", "#0x10, lsl #12".
string shifted(const Op& o, const string& U) {
    if (o.k == Op::IMM) {
        uint64_t v = (uint64_t)o.imm;
        if (o.sh == "lsl") v <<= o.amt;
        else if (!o.sh.empty()) unsupported("inmediato con " + o.sh);
        return "(" + U + ")" + hx(v);
    }
    string v = R(o);
    const string& s = o.sh;
    if (s.empty()) return "(" + U + ")" + v;
    string a = to_string(o.amt);
    if (s == "lsl") return "(" + U + ")((" + U + ")" + v + " << " + a + ")";
    if (s == "lsr") return "(" + U + ")(" + v + " >> " + a + ")";
    if (s == "asr") return "rt::asr<" + UT(o) + ">(" + v + ", " + a + ")";
    if (s == "ror") return "rt::ror<" + UT(o) + ">(" + v + ", " + a + ")";
    string ext;
    if (s == "uxtb") ext = "(uint64_t)(uint8_t)" + v;
    else if (s == "uxth") ext = "(uint64_t)(uint16_t)" + v;
    else if (s == "uxtw") ext = "(uint64_t)(uint32_t)" + v;
    else if (s == "uxtx") ext = "(uint64_t)" + v;
    else if (s == "sxtb") ext = "(uint64_t)(int64_t)(int8_t)" + v;
    else if (s == "sxth") ext = "(uint64_t)(int64_t)(int16_t)" + v;
    else if (s == "sxtw") ext = "(uint64_t)(int64_t)(int32_t)" + v;
    else if (s == "sxtx") ext = "(uint64_t)" + v;
    else unsupported("shift " + s);
    return "(" + U + ")(" + ext + " << " + a + ")";
}

// ------------------------------------------------------------------ registros SIMD/FP
string V(const Op& o) { return "c->vr[" + to_string(o.r) + "]"; }
bool is_fpscalar(const Op& o) { return o.k == Op::REG && string("bhsdq").find(o.rc) != string::npos; }
int scalar_size(char rc) { return rc == 'b' ? 1 : rc == 'h' ? 2 : rc == 's' ? 4 : rc == 'd' ? 8 : rc == 'q' ? 16 : 0; }
string uty(int esz) { return esz == 1 ? "uint8_t" : esz == 2 ? "uint16_t" : esz == 4 ? "uint32_t" : esz == 8 ? "uint64_t" : ""; }
string sty(int esz) { return esz == 1 ? "int8_t" : esz == 2 ? "int16_t" : esz == 4 ? "int32_t" : esz == 8 ? "int64_t" : ""; }
string fty(int esz) {
    if (esz == 4) return "float";
    if (esz == 8) return "double";
    unsupported("coma flotante de " + to_string(esz * 8) + " bits");
}
string ty(char kind, int esz) { return kind == 'u' ? uty(esz) : kind == 's' ? sty(esz) : fty(esz); }
// Tipo de los parámetros de las lambdas: 128 bits para que nada desborde (y no haya UB).
string pty(char kind, int esz) { return kind == 'u' ? "unsigned __int128" : kind == 's' ? "__int128" : fty(esz); }

struct Shape { int N, esz; };
Shape shape(const Op& o) {
    if (o.k == Op::VREG) return {o.lanes, o.esz};
    if (is_fpscalar(o)) return {1, scalar_size(o.rc)};
    unsupported("operando vectorial esperado: " + o.text);
}
string tpl(const string& T, int N) { return "<" + T + ", " + to_string(N) + ">"; }
// Fuente "b" de una operación vectorial: registro o broadcast de un elemento.
string vsrc(const Op& o, int esz) {
    if (o.k == Op::VELEM) return "rt::vbcast<" + uty(esz) + ">(" + V(o) + ", " + to_string(o.idx) + ")";
    return V(o);
}
string fread(const Op& o) {          // lee un escalar s/d como float/double
    if (o.k == Op::VELEM) return "rt::lane<" + fty(o.esz) + ">(" + V(o) + ", " + to_string(o.idx) + ")";
    return "rt::lane<" + fty(scalar_size(o.rc)) + ">(" + V(o) + ", 0)";
}
string fwrite(const Op& o, const string& e) {
    string F = fty(scalar_size(o.rc));
    return "rt::set_scalar<" + F + ">(" + V(o) + ", (" + F + ")(" + e + "));";
}

// VFPExpandImm: inmediato de 8 bits de fmov -> patrón de bits float/double.
uint64_t vfp_expand(uint32_t imm8, int esz) {
    uint64_t sign = (imm8 >> 7) & 1, b6 = (imm8 >> 6) & 1, rest = imm8 & 0x3f;
    if (esz == 4) {
        uint64_t exp = ((b6 ^ 1) << 7) | ((b6 ? 0x1fu : 0u) << 2) | ((rest >> 4) & 3);
        return (sign << 31) | (exp << 23) | ((rest & 0xf) << 19);
    }
    uint64_t exp = ((b6 ^ 1) << 10) | ((b6 ? 0xffu : 0u) << 2) | ((rest >> 4) & 3);
    return (sign << 63) | (exp << 52) | ((rest & 0xfull) << 48);
}

// ------------------------------------------------------------------ control de flujo
struct Ctx_ {
    const Insn& in;
    Env& env;
    Result& res;
    std::vector<Op> o;
    string m;
    uint64_t next() const { return in.addr + 4; }
};

string jump_to(Ctx_& x, uint64_t t) {
    if (x.env.canon) t = x.env.canon(t);
    if (x.env.in_function(t)) return "goto " + lbl(t) + ";";
    int imp = x.env.plt_import(t);
    if (imp >= 0) return "{ rt::call_import(c, " + to_string(imp) + "); return; }";
    if (!x.env.is_entry(t)) x.env.need_entry(t);
    return "{ [[clang::musttail]] return " + fname(t) + "(c); }";
}
string call_to(Ctx_& x, uint64_t t) {
    if (x.env.canon) t = x.env.canon(t);
    string lr = "c->x[30] = rt::g_base + " + hx(x.next()) + "; ";
    int imp = x.env.plt_import(t);
    if (imp >= 0) return lr + "rt::call_import(c, " + to_string(imp) + ");";
    if (!x.env.is_entry(t)) x.env.need_entry(t);
    return lr + fname(t) + "(c);";
}

// ------------------------------------------------------------------ memoria
// Dirección efectiva de un operando [base, ...] (+ post-índice opcional en o[post_i]).
// Devuelve el bloque de cálculo de "a" y la escritura de vuelta de la base.
struct Addr { string calc, wb; };
Addr address(const Ctx_& x, const Op& mem, const Op* post) {
    const Op& base = mem.sub.at(0);
    string b = reg64(base);
    string off;
    if (mem.sub.size() > 1) {
        Op ix = mem.sub[1];
        string v = ix.rc == 'w' ? "(uint32_t)" + reg64(ix) : reg64(ix);
        string a = to_string(ix.has_amt ? ix.amt : 0);
        if (ix.sh.empty() || ix.sh == "lsl" || ix.sh == "uxtx" || ix.sh == "sxtx") off = "((uint64_t)" + v + " << " + a + ")";
        else if (ix.sh == "uxtw") off = "((uint64_t)(uint32_t)" + v + " << " + a + ")";
        else if (ix.sh == "sxtw") off = "((uint64_t)(int64_t)(int32_t)" + v + " << " + a + ")";
        else unsupported("índice con " + ix.sh);
    } else if (mem.disp) off = hx((uint64_t)mem.disp);
    Addr r;
    r.calc = "uint64_t a = " + b + (off.empty() ? "" : " + " + off) + ";";
    string bdst = base.sp ? "c->sp" : "c->x[" + to_string(base.r) + "]";
    if (post) {
        if (mem.pre || mem.disp || mem.sub.size() > 1) unsupported("post-índice combinado");
        string inc = post->k == Op::IMM ? hx((uint64_t)post->imm) : reg64(*post);
        r.wb = bdst + " = a + " + inc + ";";
    } else if (mem.pre) r.wb = bdst + " = a;";
    (void)x;
    return r;
}

// Argumento de plantilla del modo de memoria para rt::ld/st/ldblk/stblk ("" = plain).
string mem_arg(const Ctx_& x, bool load) {
    int m = x.env.mem_mode;
    if (m == 3) m = load && x.env.in_spin_loop && x.env.in_spin_loop(x.in.addr) ? 2 : 0;
    return m == 0 ? "" : ", " + to_string(m);
}
string blk_arg(const string& ma) { return ma.empty() ? "" : "<" + ma.substr(2) + ">"; }

// Carga de un registro (entero o SIMD) desde "a + off". ext: 'u' sin signo, 's' con signo.
// ma: argumento de modo de memoria (mem_arg).
string load_reg(const Op& d, int size, char ext, const string& addr, const string& ma = "") {
    if (d.k == Op::REG && (d.rc == 'x' || d.rc == 'w')) {
        string T = ext == 's' ? sty(size) : uty(size);
        string cast = ext == 's' ? "(" + STy(d) + ")" : "";
        return W(d, cast + "rt::ld<" + T + ma + ">(" + addr + ")");
    }
    if (is_fpscalar(d)) {
        if (size == 16) return "rt::ldblk" + blk_arg(ma) + "(" + V(d) + ".b, " + addr + ", 16);";
        return "rt::set_scalar<" + uty(size) + ">(" + V(d) + ", rt::ld<" + uty(size) + ma + ">(" + addr + "));";
    }
    unsupported("destino de carga " + d.text);
}
string store_reg(const Op& s, int size, const string& addr, const string& ma = "") {
    if (s.k == Op::REG && (s.rc == 'x' || s.rc == 'w'))
        return "rt::st<" + uty(size) + ma + ">(" + addr + ", (" + uty(size) + ")" + reg64(s) + ");";
    if (is_fpscalar(s)) {
        if (size == 16) return "rt::stblk" + blk_arg(ma) + "(" + addr + ", " + V(s) + ".b, 16);";
        return "rt::st<" + uty(size) + ma + ">(" + addr + ", rt::lane<" + uty(size) + ">(" + V(s) + ", 0));";
    }
    unsupported("fuente de store " + s.text);
}
int reg_size(const Op& r) {
    if (r.k == Op::REG && (r.rc == 'x' || r.rc == 'w')) return r.is64() ? 8 : 4;
    if (is_fpscalar(r)) return scalar_size(r.rc);
    unsupported("tamaño de " + r.text);
}

bool do_loadstore(Ctx_& x) {
    const string& m = x.m;
    auto& o = x.o;
    static const std::map<string, std::pair<int, char>> ld = {
        {"ldr", {0, 'u'}}, {"ldur", {0, 'u'}}, {"ldrb", {1, 'u'}}, {"ldurb", {1, 'u'}}, {"ldrh", {2, 'u'}}, {"ldurh", {2, 'u'}},
        {"ldrsb", {1, 's'}}, {"ldursb", {1, 's'}}, {"ldrsh", {2, 's'}}, {"ldursh", {2, 's'}}, {"ldrsw", {4, 's'}}, {"ldursw", {4, 's'}}};
    static const std::map<string, int> stm = {{"str", 0}, {"stur", 0}, {"strb", 1}, {"sturb", 1}, {"strh", 2}, {"sturh", 2}};
    bool is_ld = ld.count(m), is_st = stm.count(m);
    bool pair_ld = m == "ldp" || m == "ldnp" || m == "ldpsw", pair_st = m == "stp" || m == "stnp";
    if (!is_ld && !is_st && !pair_ld && !pair_st) return false;
    x.res.mem = true;
    // ldr literal: ldr x0, #0x1234 (dirección absoluta dentro del .so)
    if (is_ld && o.size() == 2 && o[1].k == Op::IMM) {
        x.res.pcrel = true;
        int size = ld.at(m).first ? ld.at(m).first : reg_size(o[0]);
        x.res.code = "{ uint64_t a = rt::g_base + " + hx((uint64_t)o[1].imm) + "; " + load_reg(o[0], size, ld.at(m).second, "a") + " }";
        return true;
    }
    if (m == "prfm" || m == "prfum") return true;
    size_t mi = (pair_ld || pair_st) ? 2 : 1;
    if (o.size() <= mi || o[mi].k != Op::MEM) unsupported("forma de memoria");
    const Op* post = o.size() > mi + 1 ? &o[mi + 1] : nullptr;
    Addr ad = address(x, o[mi], post);
    string body, ma = mem_arg(x, is_ld || pair_ld);
    if (is_ld) {
        int size = ld.at(m).first ? ld.at(m).first : reg_size(o[0]);
        body = load_reg(o[0], size, ld.at(m).second, "a", ma);
    } else if (is_st) {
        int size = stm.at(m) ? stm.at(m) : reg_size(o[0]);
        body = store_reg(o[0], size, "a", ma);
    } else if (pair_ld) {
        int size = m == "ldpsw" ? 4 : reg_size(o[0]);
        char ext = m == "ldpsw" ? 's' : 'u';
        // La dirección ya está en "a": que el destino coincida con la base no afecta al segundo load.
        body = load_reg(o[0], size, ext, "a", ma) + " " + load_reg(o[1], size, ext, "a + " + to_string(size), ma);
    } else {
        int size = reg_size(o[0]);
        body = store_reg(o[0], size, "a", ma) + " " + store_reg(o[1], size, "a + " + to_string(size), ma);
    }
    x.res.code = "{ " + ad.calc + " " + body + (ad.wb.empty() ? "" : " " + ad.wb) + " }";
    return true;
}

// ld1..ld4 / st1..st4 (estructuras NEON), con lanes y replicación (ldNr).
bool do_vstruct(Ctx_& x) {
    const string& m = x.m;
    if (m.size() < 3 || (m.rfind("ld", 0) != 0 && m.rfind("st", 0) != 0) || !isdigit((unsigned char)m[2])) return false;
    bool load = m[0] == 'l';
    int nst = m[2] - '0';
    bool rep = m.size() == 4 && m[3] == 'r';
    if (m.size() > 3 && !rep) return false;
    auto& o = x.o;
    if (o.size() < 2 || o[0].k != Op::LIST || o[1].k != Op::MEM) unsupported("forma ldN/stN");
    x.res.mem = true;
    const Op& L = o[0];
    int nregs = (int)L.sub.size();
    Addr ad = address(x, o[1], o.size() > 2 ? &o[2] : nullptr);
    string body, ma = mem_arg(x, load);
    const Op& r0 = L.sub[0];
    int esz = r0.esz;
    string T = uty(esz);
    auto vr = [&](int i) { return V(L.sub[i]); };
    if (L.idx >= 0) {                       // un lane de cada registro
        for (int i = 0; i < nregs; i++) {
            string addr = "a + " + to_string(i * esz);
            body += load ? "rt::set_lane<" + T + ">(" + vr(i) + ", " + to_string(L.idx) + ", rt::ld<" + T + ma + ">(" + addr + ")); "
                         : "rt::st<" + T + ma + ">(" + addr + ", rt::lane<" + T + ">(" + vr(i) + ", " + to_string(L.idx) + ")); ";
        }
    } else if (rep) {                       // ldNr: replica un elemento en todos los lanes
        int N = r0.lanes;
        for (int i = 0; i < nregs; i++)
            body += "{ " + T + " v = rt::ld<" + T + ma + ">(a + " + to_string(i * esz) + "); rt::V128 t = rt::vzero(); for (int k = 0; k < " +
                    to_string(N) + "; k++) rt::set_lane<" + T + ">(t, k, v); " + vr(i) + " = t; } ";
    } else if (nst == 1) {                  // ld1/st1 con 1..4 registros: bloques consecutivos
        int bytes = r0.lanes * esz;
        for (int i = 0; i < nregs; i++) {
            string addr = "a + " + to_string(i * bytes);
            if (load) body += "{ rt::V128 t = rt::vzero(); rt::ldblk" + blk_arg(ma) + "(t.b, " + addr + ", " + to_string(bytes) + "); " + vr(i) + " = t; } ";
            else body += "rt::stblk" + blk_arg(ma) + "(" + addr + ", " + vr(i) + ".b, " + to_string(bytes) + "); ";
        }
    } else {                                // ld2..ld4/st2..st4: elementos entrelazados
        if (nregs != nst) unsupported("ldN con nº de registros distinto");
        int N = r0.lanes;
        if (load) {
            body += "rt::V128 t[" + to_string(nregs) + "] = {};";
            body += " for (int k = 0; k < " + to_string(N) + "; k++) for (int j = 0; j < " + to_string(nregs) + "; j++) rt::set_lane<" + T +
                    ">(t[j], k, rt::ld<" + T + ma + ">(a + (uint64_t)(k * " + to_string(nregs) + " + j) * " + to_string(esz) + "));";
            for (int i = 0; i < nregs; i++) body += " " + vr(i) + " = t[" + to_string(i) + "];";
            body += " ";
        } else {
            body += "const rt::V128* s[] = {";
            for (int i = 0; i < nregs; i++) body += (i ? ", &" : "&") + vr(i);
            body += "}; for (int k = 0; k < " + to_string(N) + "; k++) for (int j = 0; j < " + to_string(nregs) + "; j++) rt::st<" + T + ma +
                    ">(a + (uint64_t)(k * " + to_string(nregs) + " + j) * " + to_string(esz) + ", rt::lane<" + T + ">(*s[j], k)); ";
        }
    }
    x.res.code = "{ " + ad.calc + " " + body + ad.wb + " }";
    return true;
}

// Exclusivos (LDXR/STXR), acquire/release y atómicos LSE.
bool do_atomic(Ctx_& x) {
    const string& m = x.m;
    auto& o = x.o;
    auto size_of = [&](const string& suffix_src, const Op& reg) {
        char last = suffix_src.back();
        if (last == 'b') return 1;
        if (last == 'h') return 2;
        return reg.is64() ? 8 : 4;
    };
    auto addr_of = [&](const Op& mem) {
        if (mem.k != Op::MEM || mem.sub.size() != 1 || mem.disp) unsupported("dirección atómica");
        return reg64(mem.sub[0]);
    };
    static const std::set<string> ldx = {"ldxr", "ldaxr", "ldxrb", "ldaxrb", "ldxrh", "ldaxrh"};
    static const std::set<string> stx = {"stxr", "stlxr", "stxrb", "stlxrb", "stxrh", "stlxrh"};
    static const std::set<string> lda = {"ldar", "ldarb", "ldarh", "ldapr", "ldaprb", "ldaprh"};
    static const std::set<string> stl = {"stlr", "stlrb", "stlrh"};
    if (ldx.count(m) || lda.count(m)) {
        x.res.mem = true;
        int sz = size_of(m, o[0]);
        string T = uty(sz);
        string code = "{ uint64_t a = " + addr_of(o[1]) + "; " + T + " v = __atomic_load_n((" + T + "*)a, __ATOMIC_SEQ_CST); ";
        if (ldx.count(m)) code += "c->excl_addr = a; c->excl_val = v; c->excl_size = " + to_string(sz) + "; ";
        x.res.code = code + W(o[0], "v") + " }";
        return true;
    }
    if (stl.count(m)) {
        x.res.mem = true;
        int sz = size_of(m, o[0]);
        string T = uty(sz);
        x.res.code = "__atomic_store_n((" + T + "*)" + addr_of(o[1]) + ", (" + T + ")" + reg64(o[0]) + ", __ATOMIC_SEQ_CST);";
        return true;
    }
    if (stx.count(m)) {   // stxr ws, xt, [xn]: éxito = 0 si nadie tocó la memoria desde el ldxr
        x.res.mem = true;
        int sz = size_of(m, o[1]);
        string T = uty(sz);
        x.res.code = "{ uint64_t a = " + addr_of(o[2]) + "; " + T + " exp = (" + T + ")c->excl_val; bool ok = c->excl_size == " + to_string(sz) +
                     " && c->excl_addr == a && __atomic_compare_exchange_n((" + T + "*)a, &exp, (" + T + ")" + reg64(o[1]) +
                     ", false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); c->excl_size = 0; " + W(o[0], "ok ? 0u : 1u") + " }";
        return true;
    }
    if (m == "clrex") { x.res.system = true; x.res.code = "c->excl_size = 0;"; return true; }
    // LSE: ld<op>[a][l][b|h] ws, wt, [xn]   /   st<op> ws, [xn]   /   swp   /   cas
    string base = m;
    auto strip = [&](const string& suf) { if (base.size() > suf.size() && base.compare(base.size() - suf.size(), suf.size(), suf) == 0) { base.resize(base.size() - suf.size()); return true; } return false; };
    int sz = 0;
    string core = base;
    for (const char* op : {"ldadd", "ldclr", "ldset", "ldeor", "ldsmax", "ldsmin", "ldumax", "ldumin", "swp", "cas", "stadd", "stclr", "stset", "steor"}) {
        if (m.rfind(op, 0) == 0) { core = op; break; }
    }
    if (core == base && m.rfind("swp", 0) != 0 && m.rfind("cas", 0) != 0 && m.rfind("ld", 0) != 0 && m.rfind("st", 0) != 0) return false;
    static const std::set<string> lse = {"ldadd", "ldclr", "ldset", "ldeor", "ldsmax", "ldsmin", "ldumax", "ldumin", "swp", "cas", "stadd", "stclr", "stset", "steor"};
    if (!lse.count(core)) return false;
    string suf = m.substr(core.size());   // [a][l][b|h]
    if (!suf.empty() && (suf.back() == 'b' || suf.back() == 'h')) sz = suf.back() == 'b' ? 1 : 2;
    (void)strip;
    x.res.mem = true;
    bool store_form = core.rfind("st", 0) == 0;
    const Op& rs = o[0];
    if (!sz) sz = rs.is64() ? 8 : 4;
    string T = uty(sz), ST = sty(sz);
    if (core == "cas") {   // cas ws, wt, [xn]: si *a == ws escribe wt; ws = valor previo
        x.res.code = "{ " + T + "* p = (" + T + "*)" + addr_of(o[2]) + "; " + T + " exp = (" + T + ")" + reg64(rs) +
                     "; __atomic_compare_exchange_n(p, &exp, (" + T + ")" + reg64(o[1]) + ", false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); " +
                     W(rs, "exp") + " }";
        return true;
    }
    const Op& mem = store_form ? o[1] : o[2];
    string p = "(" + T + "*)" + addr_of(mem);
    string val = "(" + T + ")" + reg64(rs);
    string old;
    string k = store_form ? "ld" + core.substr(2) : core;
    if (k == "ldadd") old = "__atomic_fetch_add(" + p + ", " + val + ", __ATOMIC_SEQ_CST)";
    else if (k == "ldclr") old = "__atomic_fetch_and(" + p + ", (" + T + ")~" + val + ", __ATOMIC_SEQ_CST)";
    else if (k == "ldset") old = "__atomic_fetch_or(" + p + ", " + val + ", __ATOMIC_SEQ_CST)";
    else if (k == "ldeor") old = "__atomic_fetch_xor(" + p + ", " + val + ", __ATOMIC_SEQ_CST)";
    else if (k == "swp") old = "__atomic_exchange_n(" + p + ", " + val + ", __ATOMIC_SEQ_CST)";
    else {   // máximos/mínimos: bucle CAS
        bool sgn = k[2] == 's';
        bool mx = k.find("max") != string::npos;
        string C = sgn ? ST : T;
        old = "[&]{ " + T + "* q = " + p + "; " + T + " cur = __atomic_load_n(q, __ATOMIC_SEQ_CST); " + T + " v = " + val + "; " + T +
              " nv; do { nv = ((" + C + ")v " + (mx ? ">" : "<") + " (" + C + ")cur) ? v : cur; } while (!__atomic_compare_exchange_n(q, &cur, nv, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)); return cur; }()";
    }
    x.res.code = store_form ? "(void)" + old + ";" : W(o[1], old);
    return true;
}

// ------------------------------------------------------------------ enteros
bool do_int(Ctx_& x) {
    const string& m = x.m;
    auto& o = x.o;
    string& out = x.res.code;
    auto vector_form = [&] { return !o.empty() && (o[0].k == Op::VREG || is_fpscalar(o[0]) || o[0].k == Op::VELEM); };

    // --- suma/resta y comparaciones
    if (m == "add" || m == "sub" || m == "adds" || m == "subs" || m == "cmp" || m == "cmn" || m == "neg" || m == "negs") {
        if (vector_form()) return false;
        Op d, a, b;
        if (m == "cmp" || m == "cmn") { a = o[0]; b = o[1]; d = a; d.zr = true; d.sp = false; }
        else if (m == "neg" || m == "negs") { d = o[0]; b = o[1]; a = d; a.zr = true; a.sp = false; }
        else { d = o[0]; a = o[1]; b = o[2]; }
        string U = UT(d.k == Op::REG ? d : a);
        if (m == "cmp" || m == "cmn") U = UT(a);
        bool sub = m == "sub" || m == "subs" || m == "cmp" || m == "neg" || m == "negs";
        bool set = m == "adds" || m == "subs" || m == "cmp" || m == "cmn" || m == "negs";
        string A = "(" + U + ")" + R(a), B = shifted(b, U);
        if (set) out = W(d, "rt::addc<" + U + ">(c, " + A + ", " + (sub ? "(" + U + ")~" + B : B) + ", " + (sub ? "1" : "0") + ", true)");
        else out = W(d, A + (sub ? " - " : " + ") + B);
        return true;
    }
    if (m == "adc" || m == "adcs" || m == "sbc" || m == "sbcs" || m == "ngc" || m == "ngcs") {
        Op d = o[0], a, b;
        if (m == "ngc" || m == "ngcs") { b = o[1]; a = d; a.zr = true; } else { a = o[1]; b = o[2]; }
        string U = UT(d);
        bool sub = m[0] == 's' || m[0] == 'n';
        bool set = m.back() == 's';
        string B = sub ? "(" + U + ")~" + R(b) : R(b);
        out = W(d, "rt::addc<" + U + ">(c, (" + U + ")" + R(a) + ", " + B + ", (" + U + ")c->c, " + (set ? "true" : "false") + ")");
        return true;
    }
    // --- lógicas
    static const std::map<string, string> logic = {{"and", "A & B"}, {"ands", "A & B"}, {"orr", "A | B"}, {"eor", "A ^ B"}, {"bic", "A & ~B"},
                                                   {"bics", "A & ~B"}, {"orn", "A | ~B"}, {"eon", "A ^ ~B"}};
    if (logic.count(m) || m == "tst" || (m == "mvn" && !vector_form())) {
        if (vector_form()) return false;
        Op d, a, b;
        string expr;
        if (m == "tst") { a = o[0]; b = o[1]; d = a; d.zr = true; expr = "A & B"; }
        else if (m == "mvn") { d = o[0]; b = o[1]; a = d; expr = "~B"; }
        else { d = o[0]; a = o[1]; b = o[2]; expr = logic.at(m); }
        string U = UT(m == "tst" ? a : d);
        string A = "(" + U + ")" + (m == "mvn" ? "0" : R(a)), B = "(" + U + ")" + shifted(b, U);
        auto rep = [](string s, const string& from, const string& to) { size_t p; while ((p = s.find(from)) != string::npos) s.replace(p, from.size(), to); return s; };
        string e = rep(rep(expr, "A", A), "B", B);
        if (m == "ands" || m == "bics" || m == "tst") out = "{ " + U + " r = (" + U + ")(" + e + "); rt::nz<" + U + ">(c, r); " + W(d, "r") + " }";
        else out = W(d, e);
        return true;
    }
    // --- movimientos de inmediatos y registros
    if (m == "movz" || m == "movn") {
        uint64_t v = (uint64_t)o[1].imm << (o[1].sh == "lsl" ? o[1].amt : 0);
        if (m == "movn") v = ~v;
        out = W(o[0], hx(v));
        return true;
    }
    if (m == "movk") {
        int s = o[1].sh == "lsl" ? o[1].amt : 0;
        uint64_t mask = 0xffffull << s;
        out = W(o[0], "(" + R(o[0]) + " & " + hx(~mask) + ") | " + hx(((uint64_t)o[1].imm & 0xffff) << s));
        return true;
    }
    if (m == "mov" && o.size() == 2 && o[0].is_int_reg()) {
        if (o[1].k == Op::IMM) { out = W(o[0], hx((uint64_t)o[1].imm)); return true; }
        if (o[1].is_int_reg()) { out = W(o[0], R(o[1])); return true; }
        if (o[1].k == Op::VELEM) {   // umov
            out = W(o[0], "rt::lane<" + uty(o[1].esz) + ">(" + V(o[1]) + ", " + to_string(o[1].idx) + ")");
            return true;
        }
        return false;
    }
    // --- desplazamientos
    if ((m == "lsl" || m == "lsr" || m == "asr" || m == "ror") && o.size() == 3 && o[0].is_int_reg()) {
        string U = UT(o[0]), A = R(o[1]);
        string s = o[2].k == Op::IMM ? to_string(o[2].imm) : "(" + R(o[2]) + " & " + to_string(width(o[0]) - 1) + ")";
        if (m == "lsl") out = W(o[0], "(" + U + ")(" + A + " << " + s + ")");
        else if (m == "lsr") out = W(o[0], A + " >> " + s);
        else if (m == "asr") out = W(o[0], "rt::asr<" + U + ">(" + A + ", " + s + ")");
        else out = W(o[0], "rt::ror<" + U + ">(" + A + ", " + s + ")");
        return true;
    }
    // --- campos de bits
    if (m == "ubfx" || m == "sbfx" || m == "ubfiz" || m == "sbfiz" || m == "bfi" || m == "bfxil" || m == "bfc" || m == "ubfm" || m == "sbfm" || m == "bfm") {
        if (!o[0].is_int_reg()) return false;
        string U = UT(o[0]);
        int Wd = width(o[0]);
        int immr, imms;
        bool bfc = m == "bfc";
        int lsb = (int)o[bfc ? 1 : 2].imm, w = (int)o[bfc ? 2 : 3].imm;
        if (m == "ubfm" || m == "sbfm" || m == "bfm") { immr = lsb; imms = w; }
        else if (m == "ubfx" || m == "sbfx" || m == "bfxil") { immr = lsb; imms = lsb + w - 1; }
        else { immr = (Wd - lsb) % Wd; imms = w - 1; }
        string sr = bfc ? "(" + U + ")0" : "(" + U + ")" + R(o[1]);
        string args = ", " + to_string(immr) + ", " + to_string(imms) + ")";
        if (m[0] == 'u') out = W(o[0], "rt::ubfm<" + U + ">(" + sr + args);
        else if (m[0] == 's') out = W(o[0], "rt::sbfm<" + U + ">(" + sr + args);
        else out = W(o[0], "rt::bfm<" + U + ">(" + R(o[0]) + ", " + sr + args);
        return true;
    }
    if (m == "uxtb" || m == "uxth" || m == "sxtb" || m == "sxth" || m == "sxtw") {
        string src = R(o[1]);
        string e = m == "uxtb" ? "(uint8_t)" + src : m == "uxth" ? "(uint16_t)" + src
                 : "(" + STy(o[0]) + ")(" + (m == "sxtb" ? "int8_t" : m == "sxth" ? "int16_t" : "int32_t") + ")" + src;
        out = W(o[0], e);
        return true;
    }
    if (m == "extr") {
        string U = UT(o[0]);
        int s = (int)o[3].imm, Wd = width(o[0]);
        out = s == 0 ? W(o[0], R(o[2])) : W(o[0], "(" + U + ")((" + R(o[2]) + " >> " + to_string(s) + ") | ((" + U + ")" + R(o[1]) + " << " + to_string(Wd - s) + "))");
        return true;
    }
    // --- multiplicación y división
    if (m == "mul" || m == "madd" || m == "msub" || m == "mneg") {
        if (vector_form()) return false;
        string U = UT(o[0]), P = "(" + U + ")(" + R(o[1]) + " * " + R(o[2]) + ")";
        if (m == "mul") out = W(o[0], P);
        else if (m == "mneg") out = W(o[0], "(" + U + ")0 - " + P);
        else out = W(o[0], R(o[3]) + (m == "madd" ? " + " : " - ") + P);
        return true;
    }
    if (m == "smull" || m == "umull" || m == "smaddl" || m == "umaddl" || m == "smsubl" || m == "umsubl" || m == "smnegl" || m == "umnegl") {
        if (vector_form()) return false;
        bool s = m[0] == 's';
        string ext = s ? "(uint64_t)(int64_t)(int32_t)" : "(uint64_t)(uint32_t)";
        string P = "(" + ext + R(o[1]) + " * " + ext + R(o[2]) + ")";
        if (m == "smull" || m == "umull") out = W(o[0], P);
        else if (m.find("negl") != string::npos) out = W(o[0], "(uint64_t)0 - " + P);
        else out = W(o[0], R(o[3]) + (m.find("addl") != string::npos ? " + " : " - ") + P);
        return true;
    }
    if (m == "smulh") { out = W(o[0], "rt::smulh(" + R(o[1]) + ", " + R(o[2]) + ")"); return true; }
    if (m == "umulh") { out = W(o[0], "rt::umulh(" + R(o[1]) + ", " + R(o[2]) + ")"); return true; }
    if (m == "sdiv") { out = W(o[0], "rt::sdiv<" + STy(o[0]) + ">((" + STy(o[0]) + ")" + R(o[1]) + ", (" + STy(o[0]) + ")" + R(o[2]) + ")"); return true; }
    if (m == "udiv") { out = W(o[0], "rt::udiv<" + UT(o[0]) + ">(" + R(o[1]) + ", " + R(o[2]) + ")"); return true; }
    // --- selección condicional
    if (m == "csel" || m == "csinc" || m == "csinv" || m == "csneg") {
        if (!o[0].is_int_reg()) return false;
        string U = UT(o[0]), B = R(o[2]);
        string alt = m == "csel" ? B : m == "csinc" ? "(" + U + ")(" + B + " + 1)" : m == "csinv" ? "(" + U + ")~" + B : "(" + U + ")(0 - " + B + ")";
        out = W(o[0], "rt::cond(c, " + to_string(o[3].cc) + ") ? (" + U + ")" + R(o[1]) + " : (" + U + ")" + alt);
        return true;
    }
    if (m == "cset" || m == "csetm") {
        out = W(o[0], "rt::cond(c, " + to_string(o[1].cc) + ") ? " + (m == "cset" ? "1" : "(" + UT(o[0]) + ")~(" + UT(o[0]) + ")0") + " : 0");
        return true;
    }
    if (m == "cinc" || m == "cinv" || m == "cneg") {
        string U = UT(o[0]), A = R(o[1]);
        string t = m == "cinc" ? "(" + U + ")(" + A + " + 1)" : m == "cinv" ? "(" + U + ")~" + A : "(" + U + ")(0 - " + A + ")";
        out = W(o[0], "rt::cond(c, " + to_string(o[2].cc) + ") ? " + t + " : (" + U + ")" + A);
        return true;
    }
    if (m == "ccmp" || m == "ccmn") {
        string U = UT(o[0]), B = shifted(o[1], U);
        string op = m == "ccmp" ? "rt::addc<" + U + ">(c, (" + U + ")" + R(o[0]) + ", (" + U + ")~" + B + ", 1, true)"
                                : "rt::addc<" + U + ">(c, (" + U + ")" + R(o[0]) + ", " + B + ", 0, true)";
        out = "if (rt::cond(c, " + to_string(o[3].cc) + ")) (void)" + op + "; else rt::set_nzcv(c, " + to_string(o[2].imm) + ");";
        return true;
    }
    // --- bits
    if ((m == "clz" || m == "cls" || m == "rbit") && o[0].is_int_reg()) {
        out = W(o[0], "rt::" + m + "<" + UT(o[0]) + ">(" + R(o[1]) + ")");
        return true;
    }
    if ((m == "rev" || m == "rev16" || m == "rev32") && o[0].is_int_reg()) {
        string A = R(o[1]);
        if (m == "rev") out = W(o[0], o[0].is64() ? "__builtin_bswap64(" + A + ")" : "__builtin_bswap32(" + A + ")");
        else if (m == "rev16") {
            string M = o[0].is64() ? "0x00ff00ff00ff00ffull" : "0x00ff00ffu";
            out = W(o[0], "((" + A + " >> 8) & " + M + ") | ((" + A + " & " + M + ") << 8)");
        } else out = W(o[0], "((uint64_t)__builtin_bswap32((uint32_t)(" + A + " >> 32)) << 32) | __builtin_bswap32((uint32_t)" + A + ")");
        return true;
    }
    // --- direcciones relativas al PC (Capstone ya da la dirección absoluta)
    if (m == "adr" || m == "adrp") {
        x.res.pcrel = true;
        out = W(o[0], "rt::g_base + " + hx((uint64_t)o[1].imm));
        return true;
    }
    return false;
}

// ------------------------------------------------------------------ saltos
bool do_branch(Ctx_& x) {
    const string& m = x.m;
    auto& o = x.o;
    string& out = x.res.code;
    if (m == "b" ) { x.res.branch = true; out = jump_to(x, (uint64_t)o[0].imm); return true; }
    if (m.size() > 2 && m.rfind("b.", 0) == 0) {
        x.res.branch = true;
        int cc = cond_code(m.substr(2));
        if (cc < 0) unsupported("condición " + m);
        out = "if (rt::cond(c, " + to_string(cc) + ")) " + jump_to(x, (uint64_t)o[0].imm);
        return true;
    }
    if (m == "cbz" || m == "cbnz") {
        x.res.branch = true;
        out = "if (" + R(o[0]) + (m == "cbz" ? " == 0) " : " != 0) ") + jump_to(x, (uint64_t)o[1].imm);
        return true;
    }
    if (m == "tbz" || m == "tbnz") {
        x.res.branch = true;
        out = "if (((" + reg64(o[0]) + " >> " + to_string(o[1].imm) + ") & 1) " + (m == "tbz" ? "== 0) " : "!= 0) ") + jump_to(x, (uint64_t)o[2].imm);
        return true;
    }
    if (m == "bl") { x.res.branch = true; out = call_to(x, (uint64_t)o[0].imm); return true; }
    if (m == "blr") {
        x.res.branch = true;
        out = "{ uint64_t t = " + reg64(o[0]) + "; c->x[30] = rt::g_base + " + hx(x.next()) + "; c->pc = t; rt::dispatch(c); }";
        return true;
    }
    if (m == "br") {
        x.res.branch = true;
        const std::vector<uint64_t>* tg = x.env.switch_targets(x.in.addr);
        if (tg && !tg->empty()) {   // switch table resuelta por Ghidra
            out = "switch (" + reg64(o[0]) + " - rt::g_base) {";
            for (uint64_t t : *tg) {
                if (!x.env.in_function(t)) unsupported("destino de switch fuera de la función");
                out += " case " + hx(t) + ": goto " + lbl(t) + ";";
            }
            out += " default: c->pc = " + reg64(o[0]) + "; [[clang::musttail]] return rt::dispatch(c); }";
            return true;
        }
        out = "{ c->pc = " + reg64(o[0]) + "; [[clang::musttail]] return rt::dispatch(c); }";
        return true;
    }
    if (m == "ret") { x.res.branch = true; out = "return;"; return true; }
    return false;
}

// ------------------------------------------------------------------ sistema
bool do_system(Ctx_& x) {
    const string& m = x.m;
    auto& o = x.o;
    static const std::set<string> nops = {"nop", "yield", "bti", "paciasp", "autiasp", "pacibsp", "autibsp", "pacia1716", "autia1716",
                                          "pacib1716", "autib1716", "paciaz", "autiaz", "pacibz", "autibz", "xpaclri", "pacm", "hint",
                                          "prfm", "prfum", "isb", "csdb", "sevl", "wfe", "wfi", "sev", "esb", "psb"};
    if (nops.count(m)) { x.res.system = true; x.res.code = "/* nop */"; return true; }
    if (m == "dmb" || m == "dsb") { x.res.system = true; x.res.code = "__atomic_thread_fence(__ATOMIC_SEQ_CST);"; return true; }
    if (m == "brk" || m == "udf" || m == "hlt") {
        x.res.system = true;
        x.res.code = "rt::trap(c, rt::g_base + " + hx(x.in.addr) + ", \"" + m + "\");";
        return true;
    }
    if (m == "mrs" || m == "msr") {
        x.res.system = true;
        const Op& sr = m == "mrs" ? o[1] : o[0];
        const Op& rg = m == "mrs" ? o[0] : o[1];
        string field;
        if (sr.text == "tpidr_el0") field = "c->tpidr_el0";
        else if (sr.text == "fpcr") field = "c->fpcr";
        else if (sr.text == "fpsr") field = "c->fpsr";
        else if (sr.text == "s3_3_c2_c5_1" && m == "mrs") {
            // GCSPR_EL0 (Guarded Control Stack, v9.4). Solo lo lee libunwind, y detrás de
            // chkfeat, que aquí dice "sin GCS". Devolver 0 = "no hay pila GCS".
            x.res.code = W(rg, "(uint64_t)0");
            return true;
        } else if (sr.text == "nzcv") {
            x.res.code = m == "mrs" ? W(rg, "(uint64_t)rt::get_nzcv(c) << 28") : "rt::set_nzcv(c, (unsigned)(" + reg64(rg) + " >> 28) & 15);";
            return true;
        } else unsupported("registro de sistema " + sr.text);
        x.res.code = m == "mrs" ? W(rg, field) : field + " = " + reg64(rg) + ";";
        return true;
    }
    // GCSPOPM (sysl xt, #3, c7, c7, #1) y GCSPUSHM (sys #3, c7, c7, #0, xt): Guarded Control
    // Stack. Solo aparecen en libunwind tras comprobar con chkfeat (que aquí es NOP = "sin GCS"),
    // así que no deberían ejecutarse. Si se ejecutaran: pop devuelve 0 (pila GCS vacía), push no hace nada.
    if (m == "sysl" && x.in.ops.find("#3, c7, c7, #1") != string::npos) { x.res.system = true; x.res.code = W(o[0], "(uint64_t)0"); return true; }
    if (m == "sys" && x.in.ops.rfind("#3, c7, c7, #0,", 0) == 0) { x.res.system = true; x.res.code = "/* gcspushm: nop */"; return true; }
    // STG (MTE, v8.5): escribe la etiqueta de un granulo de 16 bytes, no los datos. Sin MTE no
    // hay etiquetas: solo se conserva la escritura de vuelta de la base (formas pre/post-índice).
    if (m == "stg") {
        x.res.system = true;
        Addr ad = address(x, o[1], o.size() > 2 ? &o[2] : nullptr);
        x.res.code = ad.wb.empty() ? "/* stg: nop (sin MTE) */" : "{ " + ad.calc + " " + ad.wb + " }";
        return true;
    }
    return false;
}

// ------------------------------------------------------------------ coma flotante escalar
int fround_mode(const string& m) {   // sufijo de fcvt*/frint*
    char k = m[m.size() - 2 == 'z' ? 0 : 0];
    (void)k;
    if (m.find("fcvtz") == 0 || m == "frintz") return 3;
    if (m.find("fcvtm") == 0 || m == "frintm") return 2;
    if (m.find("fcvtp") == 0 || m == "frintp") return 1;
    if (m.find("fcvta") == 0 || m == "frinta") return 4;
    return 0;   // fcvtn*, frintn, frintx, frinti (modo actual = nearest-even)
}

bool do_fp(Ctx_& x) {
    const string& m = x.m;
    auto& o = x.o;
    string& out = x.res.code;
    if (o.empty()) return false;
    bool vec = o[0].k == Op::VREG;
    if (vec) return false;   // las formas vectoriales van por do_neon
    if (m == "fmov") {
        const Op &d = o[0], &s = o[1];
        if (s.k == Op::FIMM) {
            int esz = scalar_size(d.rc);
            uint32_t imm8 = (x.in.word >> 13) & 0xff;
            out = "rt::set_scalar<" + uty(esz) + ">(" + V(d) + ", " + hx(vfp_expand(imm8, esz)) + ");";
            return true;
        }
        if (is_fpscalar(d) && s.is_int_reg()) { out = "rt::set_scalar<" + uty(reg_size(s)) + ">(" + V(d) + ", " + R(s) + ");"; return true; }
        if (d.is_int_reg() && is_fpscalar(s)) { out = W(d, "rt::lane<" + uty(reg_size(d)) + ">(" + V(s) + ", 0)"); return true; }
        if (d.k == Op::VELEM && s.is_int_reg()) { out = "rt::set_lane<uint64_t>(" + V(d) + ", " + to_string(d.idx) + ", " + R(s) + ");"; return true; }
        if (d.is_int_reg() && s.k == Op::VELEM) { out = W(d, "rt::lane<uint64_t>(" + V(s) + ", " + to_string(s.idx) + ")"); return true; }
        if (is_fpscalar(d) && is_fpscalar(s)) { int e = scalar_size(d.rc); out = "rt::set_scalar<" + uty(e) + ">(" + V(d) + ", rt::lane<" + uty(e) + ">(" + V(s) + ", 0));"; return true; }
        return false;
    }
    if (!is_fpscalar(o[0]) && !o[0].is_int_reg()) return false;
    static const std::map<string, string> bin = {{"fadd", "rt::fadd(A, B)"}, {"fsub", "rt::fsub(A, B)"}, {"fmul", "rt::fmul(A, B)"},
                                                 {"fdiv", "rt::fdiv(A, B)"}, {"fnmul", "rt::fneg(rt::fmul(A, B))"}, {"fmax", "rt::fmax_(A, B)"},
                                                 {"fmin", "rt::fmin_(A, B)"}, {"fmaxnm", "rt::fmaxnm(A, B)"}, {"fminnm", "rt::fminnm(A, B)"},
                                                 {"fabd", "rt::fabs_(rt::fsub(A, B))"}};
    auto rep = [](string s, const string& a, const string& b) {
        size_t p;
        while ((p = s.find("A")) != string::npos) s.replace(p, 1, a);
        // B aparece una vez y ya sin colisiones con nombres (A ya sustituida no contiene 'B' mayúscula)
        while ((p = s.find("B")) != string::npos) s.replace(p, 1, b);
        return s;
    };
    if (bin.count(m) && o.size() == 3 && is_fpscalar(o[0])) {
        if (scalar_size(o[0].rc) == 2) unsupported("fp16");
        out = fwrite(o[0], rep(bin.at(m), "a_", "b_"));
        out = "{ auto a_ = " + fread(o[1]) + "; auto b_ = " + fread(o[2]) + "; " + out + " }";
        return true;
    }
    if (m == "fmadd" || m == "fmsub" || m == "fnmadd" || m == "fnmsub") {
        string a = fread(o[1]), b = fread(o[2]), acc = fread(o[3]);
        string e = m == "fmadd" ? "rt::fmuladd(ac_, a_, b_)" : m == "fmsub" ? "rt::fmuladd(ac_, rt::fneg(a_), b_)"
                 : m == "fnmadd" ? "rt::fmuladd(rt::fneg(ac_), rt::fneg(a_), b_)" : "rt::fmuladd(rt::fneg(ac_), a_, b_)";
        out = "{ auto a_ = " + a + "; auto b_ = " + b + "; auto ac_ = " + acc + "; " + fwrite(o[0], e) + " }";
        return true;
    }
    if ((m == "fneg" || m == "fabs" || m == "fsqrt") && is_fpscalar(o[0])) {
        string f = m == "fneg" ? "rt::fneg" : m == "fabs" ? "rt::fabs_" : "rt::fsqrt";
        out = fwrite(o[0], f + "(" + fread(o[1]) + ")");
        return true;
    }
    if (m.rfind("frint", 0) == 0 && is_fpscalar(o[0])) {
        out = fwrite(o[0], "rt::frint(" + fread(o[1]) + ", " + to_string(fround_mode(m)) + ")");
        return true;
    }
    if (m == "fcmp" || m == "fcmpe") {
        string b = o[1].k == Op::FIMM ? "(" + fty(scalar_size(o[0].rc)) + ")0" : fread(o[1]);
        out = "rt::fcmp(c, " + fread(o[0]) + ", " + b + ");";
        return true;
    }
    if (m == "fccmp" || m == "fccmpe") {
        out = "if (rt::cond(c, " + to_string(o[3].cc) + ")) rt::fcmp(c, " + fread(o[0]) + ", " + fread(o[1]) + "); else rt::set_nzcv(c, " + to_string(o[2].imm) + ");";
        return true;
    }
    if (m == "fcsel") {
        int e = scalar_size(o[0].rc);
        string U = uty(e);
        out = "rt::set_scalar<" + U + ">(" + V(o[0]) + ", rt::cond(c, " + to_string(o[3].cc) + ") ? rt::lane<" + U + ">(" + V(o[1]) + ", 0) : rt::lane<" + U + ">(" + V(o[2]) + ", 0));";
        return true;
    }
    if (m == "fcvt") {
        int de = scalar_size(o[0].rc), se = scalar_size(o[1].rc);
        if (se == 2 && de != 2) {   // half -> float/double (exacto; ver rt::half_to)
            out = fwrite(o[0], "rt::half_to<" + fty(de) + ">(rt::lane<uint16_t>(" + V(o[1]) + ", 0))");
            return true;
        }
        if (de == 2 && se != 2) {   // float/double -> half (ver rt::to_half)
            out = "rt::set_scalar<uint16_t>(" + V(o[0]) + ", rt::to_half<" + fty(se) + ">(" + fread(o[1]) + "));";
            return true;
        }
        if (de == 2 || se == 2) unsupported("fcvt half -> half");
        out = fwrite(o[0], "(" + fty(de) + ")" + fread(o[1]));
        return true;
    }
    // fcvt{z,m,p,n,a}{s,u}: float -> entero (registro entero o escalar SIMD), con #fbits opcional
    if (m.size() == 6 && m.rfind("fcvt", 0) == 0 && (m[5] == 's' || m[5] == 'u') && string("zmpna").find(m[4]) != string::npos) {
        bool sgn = m[5] == 's';
        int mode = fround_mode(m);
        string src = fread(o[1]);
        if (o.size() == 3) src = "std::ldexp(" + src + ", " + to_string(o[2].imm) + ")";
        if (o[0].is_int_reg()) {
            string I = sgn ? STy(o[0]) : UT(o[0]);
            out = W(o[0], "rt::fcvt_int<" + I + ">(" + src + ", " + to_string(mode) + ")");
        } else {
            int e = scalar_size(o[0].rc);
            string I = sgn ? sty(e) : uty(e);
            out = "rt::set_scalar<" + I + ">(" + V(o[0]) + ", rt::fcvt_int<" + I + ">(" + src + ", " + to_string(mode) + "));";
        }
        return true;
    }
    if ((m == "scvtf" || m == "ucvtf") && is_fpscalar(o[0])) {
        bool sgn = m[0] == 's';
        string src;
        if (o[1].is_int_reg()) src = "(" + string(sgn ? STy(o[1]) : UT(o[1])) + ")" + R(o[1]);
        else { int e = scalar_size(o[1].rc); src = "rt::lane<" + (sgn ? sty(e) : uty(e)) + ">(" + V(o[1]) + ", 0)"; }
        string F = fty(scalar_size(o[0].rc));
        string e = "(" + F + ")" + src;
        if (o.size() == 3) e = "std::ldexp(" + e + ", -" + to_string(o[2].imm) + ")";
        out = fwrite(o[0], e);
        return true;
    }
    return false;
}

// ------------------------------------------------------------------ NEON
// Construye "rt::vmapN<T, N>(d, ..., [](P a, P b) { return EXPR; });"
string vmap(int arity, const string& T, int N, const string& P, const string& d, const string& a, const string& b, const string& expr) {
    string t = tpl(T, N);
    if (arity == 1) return "rt::vmap1" + t + "(" + d + ", " + a + ", [](" + P + " a) { return " + expr + "; });";
    if (arity == 2) return "rt::vmap2" + t + "(" + d + ", " + a + ", " + b + ", [](" + P + " a, " + P + " b) { return " + expr + "; });";
    return "rt::vmap3" + t + "(" + d + ", " + a + ", " + b + ", [](" + P + " d, " + P + " a, " + P + " b) { return " + expr + "; });";
}

bool do_neon(Ctx_& x) {
    string m = x.m;
    auto& o = x.o;
    string& out = x.res.code;
    if (o.empty()) return false;
    const Op& d = o[0];
    bool dvec = d.k == Op::VREG || is_fpscalar(d) || d.k == Op::VELEM;
    if (!dvec && m != "umov" && m != "smov" && m != "mov" && m != "fmov") return false;

    // ---------------- movimientos de elementos
    if (m == "umov" || m == "smov" || (m == "mov" && d.is_int_reg() && o[1].k == Op::VELEM)) {
        const Op& s = o[1];
        string v = "rt::lane<" + (m == "smov" ? sty(s.esz) : uty(s.esz)) + ">(" + V(s) + ", " + to_string(s.idx) + ")";
        out = W(d, m == "smov" ? "(" + STy(d) + ")" + v : v);
        return true;
    }
    if ((m == "mov" || m == "ins") && d.k == Op::VELEM) {
        const Op& s = o[1];
        string T = uty(d.esz);
        string v = s.is_int_reg() ? "(" + T + ")" + reg64(s) : "rt::lane<" + T + ">(" + V(s) + ", " + to_string(s.idx) + ")";
        out = "rt::set_lane<" + T + ">(" + V(d) + ", " + to_string(d.idx) + ", " + v + ");";
        return true;
    }
    if (m == "mov" && d.k == Op::VREG && o[1].k == Op::VREG) {   // alias de orr v, v, v
        out = d.lanes * d.esz == 16 ? V(d) + " = " + V(o[1]) + ";" : "{ rt::V128 t = rt::vzero(); std::memcpy(t.b, " + V(o[1]) + ".b, 8); " + V(d) + " = t; }";
        return true;
    }
    if ((m == "mov" || m == "dup") && is_fpscalar(d) && o[1].k == Op::VELEM) {   // dup escalar
        string T = uty(o[1].esz);
        out = "rt::set_scalar<" + T + ">(" + V(d) + ", rt::lane<" + T + ">(" + V(o[1]) + ", " + to_string(o[1].idx) + "));";
        return true;
    }
    if (m == "dup" && d.k == Op::VREG) {
        string T = uty(d.esz);
        string v = o[1].is_int_reg() ? "(" + T + ")" + reg64(o[1]) : "rt::lane<" + T + ">(" + V(o[1]) + ", " + to_string(o[1].idx) + ")";
        out = "{ " + T + " v = " + v + "; rt::V128 t = rt::vzero(); for (int i = 0; i < " + to_string(d.lanes) + "; i++) rt::set_lane<" + T + ">(t, i, v); " + V(d) + " = t; }";
        return true;
    }
    // ---------------- inmediatos vectoriales
    if (m == "movi" || m == "mvni" || ((m == "orr" || m == "bic") && o.size() == 2 && o[1].k == Op::IMM)) {
        Shape s = shape(d);
        uint64_t v = (uint64_t)o[1].imm;
        if (o[1].sh == "lsl") v <<= o[1].amt;
        else if (o[1].sh == "msl") v = (v << o[1].amt) | ((1ull << o[1].amt) - 1);
        if (m == "mvni") v = ~v;
        string T = uty(s.esz);
        if (m == "orr" || m == "bic")
            out = vmap(1, T, s.N, "unsigned __int128", V(d), V(d), "", string("a ") + (m == "orr" ? "| " : "& ~") + "(unsigned __int128)" + hx(v));
        else
            out = "{ rt::V128 t = rt::vzero(); for (int i = 0; i < " + to_string(s.N) + "; i++) rt::set_lane<" + T + ">(t, i, (" + T + ")" + hx(v) + "); " + V(d) + " = t; }";
        return true;
    }
    if (m == "fmov" && d.k == Op::VREG && o[1].k == Op::FIMM) {
        uint32_t w = x.in.word;
        uint32_t imm8 = (((w >> 16) & 7) << 5) | ((w >> 5) & 0x1f);
        bool dbl = (w >> 29) & 1;
        int esz = dbl ? 8 : 4;
        out = "{ rt::V128 t = rt::vzero(); for (int i = 0; i < " + to_string(d.lanes) + "; i++) rt::set_lane<" + uty(esz) + ">(t, i, " +
              hx(vfp_expand(imm8, esz)) + "); " + V(d) + " = t; }";
        return true;
    }
    if (!(d.k == Op::VREG || is_fpscalar(d))) return false;
    Shape s = shape(d);
    if (s.esz == 16) return false;
    int N = s.N, E = s.esz;
    int bytes = N * E;
    std::vector<const Op*> src;
    for (size_t i = 1; i < o.size(); i++) src.push_back(&o[i]);
    auto vecop = [&](size_t i) { return i < o.size() && (o[i].k == Op::VREG || o[i].k == Op::VELEM || is_fpscalar(o[i])); };

    // ---------------- bit a bit sobre el registro entero (8 o 16 bytes)
    static const std::map<string, string> bitw = {{"and", "a & b"}, {"orr", "a | b"}, {"eor", "a ^ b"}, {"bic", "a & ~b"}, {"orn", "a | ~b"}};
    if (bitw.count(m) && o.size() == 3 && vecop(2)) {
        out = vmap(2, "uint64_t", bytes / 8, "uint64_t", V(d), V(o[1]), V(o[2]), bitw.at(m));
        return true;
    }
    if ((m == "not" || m == "mvn") && o.size() == 2) { out = vmap(1, "uint64_t", bytes / 8, "uint64_t", V(d), V(o[1]), "", "~a"); return true; }
    if (m == "bsl") { out = vmap(3, "uint64_t", bytes / 8, "uint64_t", V(d), V(o[1]), V(o[2]), "(d & a) | (~d & b)"); return true; }
    if (m == "bit") { out = vmap(3, "uint64_t", bytes / 8, "uint64_t", V(d), V(o[1]), V(o[2]), "d ^ ((d ^ a) & b)"); return true; }
    if (m == "bif") { out = vmap(3, "uint64_t", bytes / 8, "uint64_t", V(d), V(o[1]), V(o[2]), "d ^ ((d ^ a) & ~b)"); return true; }

    // ---------------- 3 operandos del mismo tipo (lane a lane)
    struct B3 { char k; const char* e; };
    static const std::map<string, B3> same3 = {
        {"add", {'u', "a + b"}}, {"sub", {'u', "a - b"}}, {"mul", {'u', "a * b"}},
        {"smax", {'s', "a > b ? a : b"}}, {"smin", {'s', "a < b ? a : b"}}, {"umax", {'u', "a > b ? a : b"}}, {"umin", {'u', "a < b ? a : b"}},
        {"shadd", {'s', "(a + b) >> 1"}}, {"uhadd", {'u', "(a + b) >> 1"}}, {"srhadd", {'s', "(a + b + 1) >> 1"}}, {"urhadd", {'u', "(a + b + 1) >> 1"}},
        {"shsub", {'s', "(a - b) >> 1"}}, {"uhsub", {'u', "(a - b) >> 1"}},
        {"sabd", {'s', "a > b ? a - b : b - a"}}, {"uabd", {'u', "a > b ? a - b : b - a"}},
        {"fadd", {'f', "rt::fadd(a, b)"}}, {"fsub", {'f', "rt::fsub(a, b)"}}, {"fmul", {'f', "rt::fmul(a, b)"}}, {"fdiv", {'f', "rt::fdiv(a, b)"}},
        {"fmax", {'f', "rt::fmax_(a, b)"}}, {"fmin", {'f', "rt::fmin_(a, b)"}}, {"fmaxnm", {'f', "rt::fmaxnm(a, b)"}}, {"fminnm", {'f', "rt::fminnm(a, b)"}},
        {"fabd", {'f', "rt::fabs_(rt::fsub(a, b))"}},
    };
    if (same3.count(m) && o.size() == 3 && vecop(1) && vecop(2) && (o[1].k == Op::VREG || is_fpscalar(o[1]))) {
        auto& b3 = same3.at(m);
        // sabd/uabd: la resta ya es positiva en __int128; luego se trunca
        out = vmap(2, ty(b3.k, E), N, pty(b3.k, E), V(d), V(o[1]), vsrc(o[2], E), b3.e);
        return true;
    }
    static const std::map<string, B3> sat3 = {{"sqadd", {'s', "a + b"}}, {"sqsub", {'s', "a - b"}}, {"uqadd", {'u', "a + b"}}, {"uqsub", {'u', "a - b"}}};
    if (sat3.count(m)) {
        auto& b3 = sat3.at(m);
        string T = ty(b3.k, E);
        string e = b3.k == 's' ? "rt::sat<" + T + ", __int128>(" + string(b3.e) + ")" : string(m == "uqsub" ? "a < b ? 0 : a - b" : "rt::sat<" + T + ", __int128>((__int128)(a + b))");
        out = vmap(2, T, N, pty(b3.k, E), V(d), V(o[1]), V(o[2]), e);
        return true;
    }
    if (m == "sshl" || m == "ushl" || m == "srshl" || m == "urshl") {
        string T = ty(m[0] == 's' && m != "sshl" ? 's' : m[0] == 's' ? 's' : 'u', E);
        if (m[0] == 'u') T = uty(E);
        out = "rt::vmap2" + tpl(T, N) + "(" + V(d) + ", " + V(o[1]) + ", " + V(o[2]) + ", [](" + T + " a, " + T + " b) { return rt::neon_shl<" + T +
              ">(a, (int8_t)b, " + (m[1] == 'r' ? "true" : "false") + "); });";
        return true;
    }
    if (m == "sqdmulh" || m == "sqrdmulh") {
        string T = sty(E);
        out = "rt::vmap2" + tpl(T, N) + "(" + V(d) + ", " + V(o[1]) + ", " + vsrc(o[2], E) + ", [](" + T + " a, " + T + " b) { return rt::sqdmulh<" + T + ">(a, b, " +
              (m == "sqrdmulh" ? "true" : "false") + "); });";
        return true;
    }
    // acumuladores: mla/mls/fmla/fmls (también por elemento)
    if (m == "saba" || m == "uaba") {
        char k = m[0] == 's' ? 's' : 'u';
        out = vmap(3, ty(k, E), N, pty(k, E), V(d), V(o[1]), V(o[2]), "d + (a > b ? a - b : b - a)");
        return true;
    }
    if (m == "mla" || m == "mls") { out = vmap(3, uty(E), N, "unsigned __int128", V(d), V(o[1]), vsrc(o[2], E), m == "mla" ? "d + a * b" : "d - a * b"); return true; }
    if (m == "fmla" || m == "fmls") {
        string F = fty(E);
        out = vmap(3, F, N, F, V(d), V(o[1]), vsrc(o[2], E), m == "fmla" ? "rt::fmuladd(d, a, b)" : "rt::fmuladd(d, rt::fneg(a), b)");
        return true;
    }
    // ---------------- comparaciones -> máscaras
    struct Cmp { char k; const char* op; };
    static const std::map<string, Cmp> cmps = {{"cmeq", {'u', "=="}}, {"cmhi", {'u', ">"}}, {"cmhs", {'u', ">="}}, {"cmgt", {'s', ">"}}, {"cmge", {'s', ">="}},
                                               {"cmle", {'s', "<="}}, {"cmlt", {'s', "<"}}, {"cmtst", {'u', "&"}},
                                               {"fcmeq", {'f', "=="}}, {"fcmgt", {'f', ">"}}, {"fcmge", {'f', ">="}}, {"fcmle", {'f', "<="}}, {"fcmlt", {'f', "<"}}};
    if (cmps.count(m)) {
        auto& cp = cmps.at(m);
        string T = ty(cp.k, E), U = uty(E);
        string b = (o[2].k == Op::IMM || o[2].k == Op::FIMM) ? "rt::vzero()" : V(o[2]);
        string pred = string(cp.op) == "&" ? "(a & b) != 0" : string("a ") + cp.op + " b";
        out = "rt::vcmp<" + T + ", " + U + ", " + to_string(N) + ">(" + V(d) + ", " + V(o[1]) + ", " + b + ", [](" + T + " a, " + T + " b) { return " + pred + "; });";
        return true;
    }
    // ---------------- unarias
    static const std::map<string, B3> un = {{"neg", {'u', "0 - a"}}, {"abs", {'s', "a < 0 ? -a : a"}}, {"fneg", {'f', "rt::fneg(a)"}},
                                            {"fabs", {'f', "rt::fabs_(a)"}}, {"fsqrt", {'f', "rt::fsqrt(a)"}}, {"cnt", {'u', "__builtin_popcount((unsigned)a)"}},
                                            {"clz", {'u', "0"}}, {"sqabs", {'s', "a < 0 ? -a : a"}}, {"sqneg", {'s', "-a"}}};
    if (un.count(m) && o.size() == 2) {
        auto& u1 = un.at(m);
        string T = ty(u1.k, E);
        string e = u1.e;
        if (m == "clz") { out = "rt::vmap1" + tpl(uty(E), N) + "(" + V(d) + ", " + V(o[1]) + ", [](" + uty(E) + " a) { return rt::clz<" + uty(E) + ">(a); });"; return true; }
        if (m == "sqabs" || m == "sqneg") e = "rt::sat<" + T + ", __int128>(" + e + ")";
        out = vmap(1, T, N, pty(u1.k, E), V(d), V(o[1]), "", e);
        return true;
    }
    if (m.rfind("frint", 0) == 0) { string F = fty(E); out = vmap(1, F, N, F, V(d), V(o[1]), "", "rt::frint(a, " + to_string(fround_mode(m)) + ")"); return true; }
    if ((m == "scvtf" || m == "ucvtf") && vecop(1)) {
        string F = fty(E), I = m[0] == 's' ? sty(E) : uty(E);
        string e = "(" + F + ")a";
        if (o.size() == 3) e = "std::ldexp(" + e + ", -" + to_string(o[2].imm) + ")";
        out = "{ rt::V128 t = rt::vzero(); for (int i = 0; i < " + to_string(N) + "; i++) { " + I + " a = rt::lane<" + I + ">(" + V(o[1]) + ", i); rt::set_lane<" + F +
              ">(t, i, " + e + "); } " + V(d) + " = t; }";
        return true;
    }
    if (m.size() == 6 && m.rfind("fcvt", 0) == 0 && (m[5] == 's' || m[5] == 'u') && string("zmpna").find(m[4]) != string::npos && vecop(1)) {
        string F = fty(E), I = m[5] == 's' ? sty(E) : uty(E);
        string a = "rt::lane<" + F + ">(" + V(o[1]) + ", i)";
        if (o.size() == 3) a = "std::ldexp(" + a + ", " + to_string(o[2].imm) + ")";
        out = "{ rt::V128 t = rt::vzero(); for (int i = 0; i < " + to_string(N) + "; i++) rt::set_lane<" + I + ">(t, i, rt::fcvt_int<" + I + ">(" + a + ", " +
              to_string(fround_mode(m)) + ")); " + V(d) + " = t; }";
        return true;
    }
    if (m == "fcvtl" || m == "fcvtl2") {   // float -> double (ensancha)
        int off = m.back() == '2' ? 2 : 0;
        out = "rt::vwiden1<double, float, 2>(" + V(d) + ", " + V(o[1]) + ", " + to_string(off) + ", [](double a) { return a; });";
        return true;
    }
    if (m == "fcvtn" || m == "fcvtn2") {
        out = "rt::vnarrow1<float, double, 2>(" + V(d) + ", " + V(o[1]) + ", " + (m.back() == '2' ? "true" : "false") + ", [](double a) { return (float)a; });";
        return true;
    }
    // ---------------- desplazamientos por inmediato
    if ((m == "shl" || m == "sshr" || m == "ushr" || m == "srshr" || m == "urshr" || m == "ssra" || m == "usra" || m == "srsra" || m == "ursra" ||
         m == "sli" || m == "sri" || m == "sqshl" || m == "uqshl") && o.size() == 3 && o[2].k == Op::IMM) {
        int sh = (int)o[2].imm;
        bool sgn = m[0] == 's' && m != "shl" && m != "sli" && m != "sri";
        string T = sgn ? sty(E) : uty(E);
        string sa = to_string(sh);
        bool round = m.find("rs") != string::npos;
        string shr = "rt::neon_shr<" + T + ">(a, " + sa + ", " + (round ? "true" : "false") + ")";
        if (m == "shl") { out = vmap(1, T, N, "unsigned __int128", V(d), V(o[1]), "", "a << " + sa); return true; }
        if (m == "sshr" || m == "ushr" || m == "srshr" || m == "urshr") {
            out = "rt::vmap1" + tpl(T, N) + "(" + V(d) + ", " + V(o[1]) + ", [](" + T + " a) { return " + shr + "; });";
            return true;
        }
        if (m == "ssra" || m == "usra" || m == "srsra" || m == "ursra") {
            out = "rt::vmap3" + tpl(T, N) + "(" + V(d) + ", " + V(o[1]) + ", " + V(o[1]) + ", [](" + T + " d, " + T + " a, " + T + ") { return (" + T + ")((" +
                  uty(E) + ")d + (" + uty(E) + ")" + shr + "); });";
            return true;
        }
        if (m == "sqshl" || m == "uqshl") {
            out = vmap(1, T, N, sgn ? "__int128" : "unsigned __int128", V(d), V(o[1]), "", "rt::sat<" + T + ", __int128>((__int128)(a << " + sa + "))");
            return true;
        }
        int Wb = E * 8;
        string mask = m == "sli" ? "((((unsigned __int128)1 << " + to_string(Wb) + ") - 1) << " + sa + ")"
                                 : "((((unsigned __int128)1 << " + to_string(Wb) + ") - 1) >> " + sa + ")";
        string ins = m == "sli" ? "(a << " + sa + ")" : (sh == Wb ? "(unsigned __int128)0" : "(a >> " + sa + ")");
        out = vmap(3, T, N, "unsigned __int128", V(d), V(o[1]), V(o[1]), "(d & ~" + mask + ") | (" + ins + " & " + mask + ")");
        return true;
    }
    // ---------------- ensanchar / estrechar (variantes "2" leen o escriben la mitad alta)
    bool two = m.size() > 1 && m.back() == '2';
    string base = two ? m.substr(0, m.size() - 1) : m;
    if (base == "sshll" || base == "ushll" || base == "shll" || base == "sxtl" || base == "uxtl") {
        const Op& a = o[1];
        bool sgn = base[0] == 's' && base != "shll";
        int se = a.esz, nn = 8 / se;
        string TD = sgn ? sty(E) : uty(E), TS = sgn ? sty(se) : uty(se);
        string sa = o.size() > 2 ? to_string(o[2].imm) : "0";
        out = "rt::vwiden1<" + TD + ", " + TS + ", " + to_string(nn) + ">(" + V(d) + ", " + V(a) + ", " + (two ? to_string(nn) : "0") + ", [](" + TD + " a) { return (" + TD +
              ")((" + uty(E) + ")a << " + sa + "); });";
        return true;
    }
    static const std::map<string, std::pair<char, const char*>> wid3 = {
        {"saddl", {'s', "a + b"}}, {"uaddl", {'u', "a + b"}}, {"ssubl", {'s', "a - b"}}, {"usubl", {'u', "a - b"}},
        {"smull", {'s', "a * b"}}, {"umull", {'u', "a * b"}}, {"sabdl", {'s', "a > b ? a - b : b - a"}}, {"uabdl", {'u', "a > b ? a - b : b - a"}}};
    static const std::map<string, std::pair<char, const char*>> widacc = {
        {"smlal", {'s', "d + a * b"}}, {"umlal", {'u', "d + a * b"}}, {"smlsl", {'s', "d - a * b"}}, {"umlsl", {'u', "d - a * b"}},
        {"sabal", {'s', "d + (a > b ? a - b : b - a)"}}, {"uabal", {'u', "d + (a > b ? a - b : b - a)"}}};
    if ((wid3.count(base) || widacc.count(base)) && d.k == Op::VREG) {
        bool acc = widacc.count(base);
        auto pr = acc ? widacc.at(base) : wid3.at(base);
        int se = E / 2, nn = 8 / se;
        string TD = pr.first == 's' ? sty(E) : uty(E), TS = pr.first == 's' ? sty(se) : uty(se);
        string P = pty(pr.first, E);
        string b = o[2].k == Op::VELEM ? "rt::vbcast<" + uty(se) + ">(" + V(o[2]) + ", " + to_string(o[2].idx) + ")" : V(o[2]);
        int off = two ? nn : 0;
        if (o[2].k == Op::VELEM) off = two ? nn : 0;   // el broadcast llena todos los lanes: el offset no cambia el valor
        string fn = acc ? "rt::vwiden2acc" : "rt::vwiden2";
        string params = acc ? "(" + P + " d, " + P + " a, " + P + " b)" : "(" + P + " a, " + P + " b)";
        out = fn + "<" + TD + ", " + TS + ", " + to_string(nn) + ">(" + V(d) + ", " + V(o[1]) + ", " + b + ", " + to_string(off) + ", []" + params + " { return " + pr.second + "; });";
        return true;
    }
    if (base == "saddw" || base == "uaddw" || base == "ssubw" || base == "usubw") {
        bool sgn = base[0] == 's';
        int se = E / 2, nn = 8 / se;
        string TD = sgn ? sty(E) : uty(E), TS = sgn ? sty(se) : uty(se), P = pty(sgn ? 's' : 'u', E);
        out = "rt::vwide<" + TD + ", " + TS + ", " + to_string(nn) + ">(" + V(d) + ", " + V(o[1]) + ", " + V(o[2]) + ", " + (two ? to_string(nn) : "0") + ", [](" + P + " a, " + P +
              " b) { return " + (base.find("add") != string::npos ? "a + b" : "a - b") + "; });";
        return true;
    }
    if (base == "xtn" || base == "sqxtn" || base == "uqxtn" || base == "sqxtun") {
        const Op& a = o[1];
        int se = a.esz, nn = 8 / E;
        if (is_fpscalar(d)) unsupported("xtn escalar");
        string TD = (base == "sqxtn") ? sty(E) : uty(E), TS = (base == "uqxtn") ? uty(se) : sty(se);
        string e = base == "xtn" ? "a" : "rt::sat<" + TD + ", __int128>((__int128)a)";
        out = "rt::vnarrow1<" + TD + ", " + TS + ", " + to_string(nn) + ">(" + V(d) + ", " + V(a) + ", " + (two ? "true" : "false") + ", [](" + TS + " a) { return " + e + "; });";
        return true;
    }
    if (base == "shrn" || base == "rshrn" || base == "sqshrn" || base == "uqshrn" || base == "sqrshrn" || base == "uqrshrn" || base == "sqshrun" || base == "sqrshrun") {
        const Op& a = o[1];
        int se = a.esz, nn = 8 / E;
        bool round = base.find("rshr") != string::npos;
        bool sat = (base[0] == 's' && base[1] == 'q') || base[0] == 'u';
        bool src_signed = base[0] == 's';
        string TS = src_signed ? sty(se) : uty(se);
        string TD = base == "sqshrn" || base == "sqrshrn" ? sty(E) : uty(E);
        string shr = "rt::neon_shr<" + TS + ">(a, " + to_string(o[2].imm) + ", " + (round ? "true" : "false") + ")";
        string e = sat ? "rt::sat<" + TD + ", __int128>((__int128)" + shr + ")" : shr;
        if (base == "shrn" || base == "rshrn") e = "(" + TD + ")rt::neon_shr<" + uty(se) + ">(a, " + to_string(o[2].imm) + ", " + (round ? "true" : "false") + ")", TS = uty(se);
        out = "rt::vnarrow1<" + TD + ", " + TS + ", " + to_string(nn) + ">(" + V(d) + ", " + V(a) + ", " + (two ? "true" : "false") + ", [](" + TS + " a) { return " + e + "; });";
        return true;
    }
    if (base == "addhn" || base == "subhn" || base == "raddhn" || base == "rsubhn") {
        int se = o[1].esz, nn = 8 / E;
        string TS = uty(se);
        string half = to_string(E * 8);
        string e = string("(") + (base.find("add") != string::npos ? "(unsigned __int128)a + b" : "(unsigned __int128)a - b") + (base[0] == 'r' ? " + ((unsigned __int128)1 << (" + half + " - 1))" : "") + ") >> " + half;
        out = "rt::vnarrow2<" + uty(E) + ", " + TS + ", " + to_string(nn) + ">(" + V(d) + ", " + V(o[1]) + ", " + V(o[2]) + ", " + (two ? "true" : "false") + ", [](" + TS + " a, " + TS + " b) { return " + e + "; });";
        return true;
    }
    // ---------------- pares y reducciones
    if ((m == "saddlp" || m == "uaddlp" || m == "sadalp" || m == "uadalp") && d.k == Op::VREG) {
        bool sgn = m[0] == 's', acc = m.find("dalp") != string::npos;
        int se = E / 2;
        out = "rt::vaddlp<" + (sgn ? sty(E) : uty(E)) + ", " + (sgn ? sty(se) : uty(se)) + ", " + to_string(N) + ", " + (acc ? "true" : "false") + ">(" + V(d) + ", " + V(o[1]) + ");";
        return true;
    }
    static const std::map<string, std::pair<char, const char*>> pairw = {
        {"addp", {'u', "a + b"}}, {"faddp", {'f', "rt::fadd(a, b)"}}, {"smaxp", {'s', "a > b ? a : b"}}, {"sminp", {'s', "a < b ? a : b"}},
        {"umaxp", {'u', "a > b ? a : b"}}, {"uminp", {'u', "a < b ? a : b"}}, {"fmaxp", {'f', "rt::fmax_(a, b)"}}, {"fminp", {'f', "rt::fmin_(a, b)"}},
        {"fmaxnmp", {'f', "rt::fmaxnm(a, b)"}}, {"fminnmp", {'f', "rt::fminnm(a, b)"}}};
    if (pairw.count(m)) {
        auto pr = pairw.at(m);
        if (o.size() == 3) {
            string T = ty(pr.first, E);
            out = "rt::vpair<" + T + ", " + to_string(N) + ">(" + V(d) + ", " + V(o[1]) + ", " + V(o[2]) + ", [](" + pty(pr.first, E) + " a, " + pty(pr.first, E) + " b) { return " + pr.second + "; });";
            return true;
        }
        // escalar: addp d0, v1.2d / faddp s0, v1.2s
        string T = ty(pr.first, E);
        out = "{ " + pty(pr.first, E) + " a = rt::lane<" + T + ">(" + V(o[1]) + ", 0), b = rt::lane<" + T + ">(" + V(o[1]) + ", 1); rt::set_scalar<" + T + ">(" + V(d) + ", (" + T + ")(" + pr.second + ")); }";
        return true;
    }
    static const std::map<string, std::pair<char, const char*>> redu = {
        {"addv", {'u', "a + b"}}, {"umaxv", {'u', "a > b ? a : b"}}, {"uminv", {'u', "a < b ? a : b"}}, {"smaxv", {'s', "a > b ? a : b"}},
        {"sminv", {'s', "a < b ? a : b"}}, {"saddlv", {'s', "a + b"}}, {"uaddlv", {'u', "a + b"}},
        {"fmaxv", {'f', "rt::fmax_(a, b)"}}, {"fminv", {'f', "rt::fmin_(a, b)"}}, {"fmaxnmv", {'f', "rt::fmaxnm(a, b)"}}, {"fminnmv", {'f', "rt::fminnm(a, b)"}}};
    if (redu.count(m) && is_fpscalar(d)) {
        auto pr = redu.at(m);
        const Op& a = o[1];
        string TS = ty(pr.first, a.esz), TR = ty(pr.first, E);
        // Las sumas largas acumulan en el tipo destino; el resto opera en el tipo de la fuente.
        string acc = (m == "saddlv" || m == "uaddlv") ? TR : TS;
        string P = (m == "saddlv" || m == "uaddlv") ? pty(pr.first, E) : pty(pr.first, a.esz);
        out = "rt::set_scalar<" + TR + ">(" + V(d) + ", (" + TR + ")rt::vreduce<" + acc + ", " + TS + ", " + to_string(a.lanes) + ">(" + V(a) + ", [](" + P + " a, " + P + " b) { return " + pr.second + "; }));";
        return true;
    }
    // ---------------- permutaciones
    if (m == "ext") {
        int k = (int)o[3].imm;
        string idx = "{";
        for (int i = 0; i < bytes; i++) idx += to_string(i + k < bytes ? i + k : 16 + (i + k - bytes)) + (i + 1 < bytes ? "," : "");
        idx += "}";
        out = "{ static const uint8_t ix[] = " + idx + "; " + V(d) + " = rt::vperm(" + V(o[1]) + ", " + V(o[2]) + ", ix, " + to_string(bytes) + "); }";
        return true;
    }
    if (m == "uzp1" || m == "uzp2" || m == "zip1" || m == "zip2" || m == "trn1" || m == "trn2") {
        int part = m.back() - '1';
        std::vector<int> el(N);
        for (int i = 0; i < N; i++) {
            if (m[0] == 'u') el[i] = 2 * i + part;                                   // de la concatenación a:b
            else if (m[0] == 'z') el[i] = (i % 2 == 0) ? (part * N / 2 + i / 2) : (N + part * N / 2 + i / 2);
            else el[i] = (i % 2 == 0) ? (i + part) : (N + i - 1 + part);
        }
        string idx = "{";
        for (int i = 0; i < N; i++)
            for (int b = 0; b < E; b++) {
                int src = el[i];
                int byte = src < N ? src * E + b : 16 + (src - N) * E + b;
                idx += to_string(byte) + ",";
            }
        idx.back() = '}';
        out = "{ static const uint8_t ix[] = " + idx + "; " + V(d) + " = rt::vperm(" + V(o[1]) + ", " + V(o[2]) + ", ix, " + to_string(bytes) + "); }";
        return true;
    }
    if (m == "rev16" || m == "rev32" || m == "rev64") {
        int blk = m == "rev16" ? 2 : m == "rev32" ? 4 : 8;
        string idx = "{";
        for (int i = 0; i < bytes; i++) {
            int b0 = (i / blk) * blk, within = (i % blk) / E, eb = i % E;
            int n_el = blk / E;
            idx += to_string(b0 + (n_el - 1 - within) * E + eb) + (i + 1 < bytes ? "," : "");
        }
        idx += "}";
        out = "{ static const uint8_t ix[] = " + idx + "; " + V(d) + " = rt::vperm(" + V(o[1]) + ", " + V(o[1]) + ", ix, " + to_string(bytes) + "); }";
        return true;
    }
    if (m == "tbl" || m == "tbx") {
        const Op& L = o[1];
        int nt = (int)L.sub.size();
        string tb = "const rt::V128* tb[] = {";
        for (int i = 0; i < nt; i++) tb += (i ? ", &" : "&") + V(L.sub[i]);
        tb += "};";
        out = "{ " + tb + " rt::V128 r = " + (m == "tbx" ? V(d) : string("rt::vzero()")) + "; for (int i = 0; i < " + to_string(bytes) + "; i++) { unsigned k = " + V(o[2]) +
              ".b[i]; if (k < " + to_string(16 * nt) + ") r.b[i] = tb[k / 16]->b[k % 16]; " + (m == "tbl" ? "else r.b[i] = 0; " : "") + "} " +
              (bytes == 8 ? "std::memset(r.b + 8, 0, 8); " : "") + V(d) + " = r; }";
        return true;
    }
    return false;
}

}  // namespace

Result translate(const Insn& in, Env& env) {
    Result res;
    try {
        Ctx_ x{in, env, res, parse_operands(in.ops), in.mnem};
        bool ok = do_branch(x) || do_system(x) || do_loadstore(x) || do_vstruct(x) || do_atomic(x) || do_int(x) || do_fp(x) || do_neon(x);
        res.ok = ok;
        if (!ok) res.code = "sin implementar";
    } catch (const Unsupported& u) {
        res.ok = false;
        res.code = u.why;
    } catch (const std::exception& e) {
        res.ok = false;
        res.code = string("error: ") + e.what();
    }
    return res;
}

}  // namespace recomp
