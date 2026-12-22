// operands.hpp — parser del texto de operandos que imprime Capstone para AArch64.
//
// Por qué parsear texto y no usar cs_detail: el struct de detalle de Capstone 5 no siempre
// rellena el "arrangement" de los lanes (p. ej. `mov w0, v1.s[0]` sale sin tamaño de
// elemento), mientras que el texto es uniforme y fácil de inspeccionar al depurar.
//
// Ejemplos de lo que entiende:
//   x0  w3  sp  wzr  v1.4s  v2.s[1]  q0  d7  s3  #0x10  #-8  #1.5  eq
//   x1, lsl #3     w2, uxtw #2     [x0, #8]!    [x0], #16    [x1, x2, lsl #3]
//   {v0.4s, v1.4s}     {v0.s, v1.s}[1]     tpidr_el0
#pragma once

#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

namespace recomp {

struct Op {
    enum Kind { REG, VREG, VELEM, IMM, FIMM, MEM, COND, LIST, NAME } k = NAME;
    // ---- registros
    char rc = 0;            // 'x','w' (enteros), 'v','q','d','s','h','b' (SIMD/FP)
    int r = -1;             // número; sp y xzr/wzr usan 31 con los flags siguientes
    bool sp = false, zr = false;
    int lanes = 0, esz = 0; // VREG: nº de lanes y tamaño de elemento en bytes; VELEM: esz
    int idx = -1;           // VELEM / lista con índice
    // ---- inmediatos
    int64_t imm = 0;
    double f = 0;
    // ---- desplazamiento o extensión aplicada al operando ("lsl", "uxtw", ...)
    std::string sh;
    int amt = 0;
    bool has_amt = false;
    // ---- memoria [base, index|#disp]
    std::vector<Op> sub;    // MEM: sub[0] = base, sub[1] = índice (si hay); LIST: registros
    int64_t disp = 0;
    bool pre = false;       // MEM con '!' (pre-índice con escritura)
    // ---- otros
    int cc = -1;            // COND: código 0..15
    std::string text;       // texto original

    bool is_int_reg() const { return k == REG && (rc == 'x' || rc == 'w'); }
    bool is64() const { return rc == 'x'; }
};

inline int cond_code(const std::string& s) {
    static const char* names[] = {"eq", "ne", "hs", "lo", "mi", "pl", "vs", "vc", "hi", "ls", "ge", "lt", "gt", "le", "al", "nv"};
    for (int i = 0; i < 16; i++) if (s == names[i]) return i;
    if (s == "cs") return 2;
    if (s == "cc") return 3;
    return -1;
}

inline std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// Divide por comas de primer nivel (fuera de [] y {}).
inline std::vector<std::string> split_top(const std::string& s) {
    std::vector<std::string> out;
    int depth = 0;
    std::string cur;
    for (char ch : s) {
        if (ch == '[' || ch == '{') depth++;
        if (ch == ']' || ch == '}') depth--;
        if (ch == ',' && depth == 0) { out.push_back(trim(cur)); cur.clear(); }
        else cur += ch;
    }
    if (!trim(cur).empty()) out.push_back(trim(cur));
    return out;
}

inline bool is_shift_word(const std::string& w) {
    return w == "lsl" || w == "lsr" || w == "asr" || w == "ror" || w == "msl" || w == "uxtb" || w == "uxth" ||
           w == "uxtw" || w == "uxtx" || w == "sxtb" || w == "sxth" || w == "sxtw" || w == "sxtx";
}

inline bool parse_imm(const std::string& t, Op& o) {
    if (t.empty() || t[0] != '#') return false;
    std::string v = t.substr(1);
    bool neg = !v.empty() && v[0] == '-';
    std::string mag = neg ? v.substr(1) : v;
    if (mag.rfind("0x", 0) == 0) {
        o.k = Op::IMM;
        uint64_t u = std::strtoull(mag.c_str() + 2, nullptr, 16);
        o.imm = neg ? -(int64_t)u : (int64_t)u;
        return true;
    }
    if (mag.find_first_of(".eE") != std::string::npos) {
        o.k = Op::FIMM;
        o.f = std::strtod(v.c_str(), nullptr);
        return true;
    }
    o.k = Op::IMM;
    o.imm = std::strtoll(v.c_str(), nullptr, 10);
    return true;
}

// Registro suelto: x0, w1, sp, wsp, xzr, wzr, v3.4s, v3.s[1], v3.s (en listas), q0, d1, s2, h3, b4
inline bool parse_reg(const std::string& t, Op& o) {
    o.text = t;
    if (t == "sp" || t == "wsp") { o.k = Op::REG; o.rc = t == "sp" ? 'x' : 'w'; o.r = 31; o.sp = true; return true; }
    if (t == "xzr" || t == "wzr") { o.k = Op::REG; o.rc = t == "xzr" ? 'x' : 'w'; o.r = 31; o.zr = true; return true; }
    if (t == "fp") { o.k = Op::REG; o.rc = 'x'; o.r = 29; return true; }
    if (t == "lr") { o.k = Op::REG; o.rc = 'x'; o.r = 30; return true; }
    if (t.size() < 2) return false;
    char c = t[0];
    if (std::string("xwvqdshb").find(c) == std::string::npos) return false;
    size_t i = 1;
    while (i < t.size() && isdigit((unsigned char)t[i])) i++;
    if (i == 1) return false;
    int num = std::atoi(t.substr(1, i - 1).c_str());
    if (num > 31) return false;
    o.rc = c;
    o.r = num;
    if (i == t.size()) { o.k = Op::REG; return true; }
    if (c != 'v' || t[i] != '.') return false;
    // v<n>.<lanes><tipo>   o   v<n>.<tipo>[idx]   o   v<n>.<tipo> (dentro de listas indexadas)
    i++;
    size_t j = i;
    while (j < t.size() && isdigit((unsigned char)t[j])) j++;
    int lanes = j > i ? std::atoi(t.substr(i, j - i).c_str()) : 0;
    if (j >= t.size()) return false;
    char ty = t[j];
    int esz = ty == 'b' ? 1 : ty == 'h' ? 2 : ty == 's' ? 4 : ty == 'd' ? 8 : ty == 'q' ? 16 : 0;
    if (!esz) return false;
    o.esz = esz;
    j++;
    if (lanes) { o.k = Op::VREG; o.lanes = lanes; return j == t.size(); }
    o.k = Op::VELEM;
    if (j < t.size() && t[j] == '[') o.idx = (int)std::strtol(t.c_str() + j + 1, nullptr, 0);   // Capstone escribe índices >= 10 en hex: [0xa]
    return true;
}

// Operando simple con posible "lsl #3" / "uxtw #2" dentro del mismo token.
inline Op parse_simple(const std::string& tok) {
    Op o;
    o.text = tok;
    std::string t = tok, rest;
    size_t sp = t.find(' ');
    if (sp != std::string::npos) { rest = trim(t.substr(sp + 1)); t = t.substr(0, sp); }
    if (!parse_reg(t, o) && !parse_imm(t, o)) {
        int cc = cond_code(t);
        if (cc >= 0) { o.k = Op::COND; o.cc = cc; }
        else { o.k = Op::NAME; }
    }
    o.text = tok;
    if (!rest.empty()) {  // p. ej. "uxtw #2" cuando Capstone lo pega al registro
        size_t s2 = rest.find(' ');
        o.sh = rest.substr(0, s2);
        if (s2 != std::string::npos) { o.amt = (int)std::strtol(rest.c_str() + s2 + 2, nullptr, 0); o.has_amt = true; }
    }
    return o;
}

inline std::vector<Op> parse_operands(const std::string& op_str) {
    std::vector<Op> out;
    for (const std::string& tok : split_top(op_str)) {
        if (tok.empty()) continue;
        // Desplazamiento/extensión separado por coma: se pega al operando anterior.
        std::string first = tok.substr(0, tok.find(' '));
        if (is_shift_word(first) && !out.empty() && out.back().k != Op::MEM) {
            Op& prev = out.back();
            prev.sh = first;
            size_t h = tok.find('#');
            if (h != std::string::npos) { prev.amt = (int)std::strtol(tok.c_str() + h + 1, nullptr, 0); prev.has_amt = true; }
            continue;
        }
        if (tok[0] == '[') {
            Op m;
            m.k = Op::MEM;
            m.text = tok;
            size_t close = tok.find(']');
            std::string inner = tok.substr(1, close - 1);
            m.pre = tok.find('!', close) != std::string::npos;
            auto parts = split_top(inner);
            m.sub.push_back(parse_simple(parts.at(0)));
            for (size_t i = 1; i < parts.size(); i++) {
                std::string p = parts[i];
                std::string w = p.substr(0, p.find(' '));
                if (p[0] == '#') { Op d; parse_imm(p, d); m.disp = d.imm; }
                else if (is_shift_word(w)) {
                    Op& ix = m.sub.back();
                    ix.sh = w;
                    size_t h = p.find('#');
                    if (h != std::string::npos) { ix.amt = (int)std::strtol(p.c_str() + h + 1, nullptr, 0); ix.has_amt = true; }
                } else m.sub.push_back(parse_simple(p));
            }
            out.push_back(m);
            continue;
        }
        if (tok[0] == '{') {
            Op l;
            l.k = Op::LIST;
            l.text = tok;
            size_t close = tok.find('}');
            for (auto& p : split_top(tok.substr(1, close - 1))) {
                // rangos "v0.4s - v3.4s" no aparecen en este binario; se rechazan.
                if (p.find(" - ") != std::string::npos) throw std::runtime_error("lista con rango: " + tok);
                l.sub.push_back(parse_simple(p));
            }
            if (close + 1 < tok.size() && tok[close + 1] == '[') l.idx = (int)std::strtol(tok.c_str() + close + 2, nullptr, 0);
            out.push_back(l);
            continue;
        }
        out.push_back(parse_simple(tok));
    }
    return out;
}

}  // namespace recomp
