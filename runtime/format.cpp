// format.cpp — guest_format: printf del invitado sobre sus argumentos AArch64 (ver guest_args.hpp).
// Se compila para el PC y para el oráculo del teléfono.
#include <cstdio>
#include <cstring>

#include "guest_args.hpp"

namespace rt {

std::string guest_format(const char* fmt, VarArgs va) {
    std::string out;
    char buf[512];
    for (const char* p = fmt; *p;) {
        if (*p != '%') { out += *p++; continue; }
        std::string spec = "%";   // especificador reconstruido, con '*' ya sustituido
        p++;
        while (*p && std::strchr("-+ #0'", *p)) spec += *p++;
        auto num = [&] {
            if (*p == '*') { p++; spec += std::to_string((int32_t)va.next_int()); return; }
            while (*p >= '0' && *p <= '9') spec += *p++;
        };
        num();
        if (*p == '.') { spec += *p++; num(); }
        std::string len;
        while (*p && std::strchr("hlLqjzt", *p)) len += *p++;
        char conv = *p ? *p++ : 0;
        switch (conv) {
        case '%': out += '%'; continue;
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'c': {
            // La longitud se normaliza a "ll" (64 bits) truncando según la original.
            uint64_t v = va.next_int();
            bool is64 = len.find('l') != std::string::npos || len == "z" || len == "j" || len == "t" || len == "q";
            long long sv;
            if (conv == 'd' || conv == 'i') sv = is64 ? (long long)(int64_t)v : len == "hh" ? (long long)(int8_t)v : len == "h" ? (long long)(int16_t)v : (long long)(int32_t)v;
            else sv = (long long)(is64 ? v : len == "hh" ? (uint8_t)v : len == "h" ? (uint16_t)v : (uint32_t)v);
            if (conv == 'c') std::snprintf(buf, sizeof buf, (spec + "c").c_str(), (int)v);
            else std::snprintf(buf, sizeof buf, (spec + "ll" + conv).c_str(), sv);
            out += buf;
            continue;
        }
        case 's': {
            const char* s = reinterpret_cast<const char*>(va.next_int());
            if (len == "l") { out += "(ls)"; continue; }   // shortcut: %ls no se formatea (no aparece hasta M3)
            std::snprintf(buf, sizeof buf, (spec + "s").c_str(), s ? s : "(null)");
            out += buf;
            continue;
        }
        case 'p': std::snprintf(buf, sizeof buf, (spec + "p").c_str(), reinterpret_cast<void*>(va.next_int())); out += buf; continue;
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A': {
            // %Lf: long double de 128 bits en AArch64; se pasa por un registro q o 16 bytes de pila.
            // shortcut: se formatea con su valor redondeado a double (std::to_string(long double)).
            double d = va.next_double();
            std::snprintf(buf, sizeof buf, (spec + conv).c_str(), d);
            out += buf;
            continue;
        }
        default: out += spec + len + (conv ? std::string(1, conv) : ""); continue;
        }
    }
    return out;
}

}  // namespace rt
