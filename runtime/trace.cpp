// trace.cpp — traza de imports común a las dos bandas (ver trace.hpp).
// Se compila igual para el PC (libpb3) y para el oráculo del teléfono (tools/oracle_phone).
#include "trace.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>
#include <vector>

#include "guest_args.hpp"

namespace rt {

namespace {

const Sig kSigs[] = {
#define SIG(n, r, a, v, f) {n, r, a, v, f},
#include "sigs.inc"
#undef SIG
};

struct Summary { uint64_t count = 0, hash = 1469598103934665603ull; };

struct ThreadTrace {
    std::string name;
    std::vector<std::string> lines;
    std::map<std::string, Summary> summary;
    uint64_t heap_n = 0, file_n = 0, children = 0;
    uint64_t stack_lo = 0, stack_hi = 0;
    int depth = 0;
    std::mutex mu;   // lines/summary: los escribe el hilo; trace_flush_all los lee desde otro
};

std::mutex g_mu;                        // registro de hilos, heap, objetos
std::vector<ThreadTrace*> g_threads;
thread_local ThreadTrace* t_tt = nullptr;
bool g_on = false;
std::string g_dir;
std::vector<std::pair<std::string, std::string>> g_alias;
uint64_t g_img_lo = 0, g_img_hi = 0;
struct Block { uint64_t size; std::string id; };
std::map<uint64_t, Block> g_heap, g_objs;   // inicio -> bloque

// Funciones de mucho volumen y deterministas: solo cuenta + hash.
const std::set<std::string> kSummary = {
    "memcpy", "memmove", "memset", "memcmp", "memchr", "strlen", "strcmp", "strncmp", "strcpy", "strncpy", "strchr", "strrchr",
    "strstr", "strcat", "strncat", "strspn", "strcspn", "strpbrk", "wcslen", "wcscmp", "wcscpy", "wmemchr", "wmemcmp",
    "rand", "rand_r", "pthread_mutex_lock", "pthread_mutex_unlock", "pthread_mutex_trylock", "pthread_getspecific",
    "pthread_setspecific", "__errno", "pthread_rwlock_rdlock", "pthread_rwlock_wrlock", "pthread_rwlock_unlock",
    "sinf", "cosf", "sincosf", "tanf", "asinf", "acosf", "atanf", "atan2f", "expf", "exp2f", "logf", "log2f", "log10f", "log1pf",
    "powf", "fmodf", "cbrtf", "lroundf", "llrintf", "ldexpf", "ldexp", "frexp", "tanhf", "coshf", "sincos", "cos", "cosh", "sinh",
    "asinh", "pow", "JNIEnv::ExceptionCheck"};
// Dependen del reloj o del planificador: se cuentan, sin hash ni línea (su número puede variar).
const std::set<std::string> kNondet = {
    "time", "clock_gettime", "gettimeofday", "nanosleep", "usleep", "sleep", "sched_yield", "gettid", "pthread_self",
    "arc4random", "arc4random_buf", "arc4random_uniform", "localtime", "strftime", "pthread_cond_wait", "pthread_cond_timedwait",
    "pthread_cond_signal", "pthread_cond_broadcast", "sem_wait", "sem_post", "select", "pthread_equal", "setpriority"};
// Comparaciones: solo importa el signo (bionic y glibc dan magnitudes distintas, tarea 0).
const std::set<std::string> kSignOnly = {"strcmp", "strncmp", "memcmp", "wcscmp", "wmemcmp"};

ThreadTrace& tt() {
    if (!t_tt) {
        t_tt = new ThreadTrace;
        std::lock_guard<std::mutex> l(g_mu);
        t_tt->name = "T?" + std::to_string(g_threads.size());   // hilo no creado por el invitado
        g_threads.push_back(t_tt);
    }
    return *t_tt;
}

std::string hex(uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "0x%" PRIx64, v);
    return b;
}

std::string lookup(std::map<uint64_t, Block>& m, uint64_t p) {
    auto it = m.upper_bound(p);
    if (it == m.begin()) return {};
    --it;
    if (p > it->first + it->second.size) return {};   // se admite "una más allá del final"
    uint64_t off = p - it->first;
    return off ? it->second.id + "+" + hex(off) : it->second.id;
}

void fnv(uint64_t& h, const std::string& s) {
    for (unsigned char ch : s) h = (h ^ ch) * 1099511628211ull;
    h = (h ^ 0xff) * 1099511628211ull;
}

uint64_t fnv_bytes(uint64_t p, uint64_t n) {
    uint64_t h = 1469598103934665603ull;
    for (uint64_t i = 0; i < n; i++) h = (h ^ ld<uint8_t>(p + i)) * 1099511628211ull;
    return h;
}

std::string fmt_double(double d) {
    char b[48];
    std::snprintf(b, sizeof b, "%a", d);
    return b;
}

std::string escape(const std::string& s, size_t max = 160) {
    std::string o = "\"";
    for (size_t i = 0; i < s.size() && i < max; i++) {
        unsigned char ch = s[i];
        if (ch == '"' || ch == '\\') o += '\\', o += (char)ch;
        else if (ch == '\n') o += "\\n";
        else if (ch < 0x20 || ch >= 0x7f) { char b[8]; std::snprintf(b, sizeof b, "\\x%02x", ch); o += b; }
        else o += (char)ch;
    }
    if (s.size() > max) o += "...(" + std::to_string(s.size()) + ")";
    return o + "\"";
}

std::string alias_path(std::string s) {
    // El prefijo más largo: $EXT (.../payback3-ext) no debe salir como "$DATA-ext".
    const std::pair<std::string, std::string>* best = nullptr;
    for (auto& a : g_alias)
        if (s.compare(0, a.first.size(), a.first) == 0 && (!best || a.first.size() > best->first.size())) best = &a;
    return best ? best->second + s.substr(best->first.size()) : s;
}

// Un argumento según su código de tipo (ver tools/py/sigs.py).
std::string fmt_arg(char k, const Ctx* c, int& gi, int& fi) {
    switch (k) {
    case 'f': return fmt_double(lane<float>(c->vr[fi++], 0));
    case 'd': return fmt_double(lane<double>(c->vr[fi++], 0));
    case 'D': fi++; return "ld";
    case 'V': gi++; return "va_list";
    default: break;
    }
    uint64_t v = gi < 8 ? c->x[gi] : ld<uint64_t>(c->sp + 8 * (gi - 8));
    gi++;
    switch (k) {
    case 'b': return std::to_string((int)(int8_t)v);
    case 'h': return std::to_string((int)(int16_t)v);
    case 'i': return std::to_string((int32_t)v);
    case 'u': return std::to_string((uint32_t)v);
    case 'l': return std::to_string((int64_t)v);
    case 'L': return std::to_string(v);
    case 's': return trace_str(v);
    case 'w': {
        if (!v) return "NULL";
        std::string s;
        for (uint64_t p = v; s.size() < 160; p += 4) { uint32_t ch = ld<uint32_t>(p); if (!ch) break; s += ch < 0x80 ? (char)ch : '?'; }
        return "L" + escape(s);
    }
    default: return trace_ptr(v);   // p, F, c, S, ?
    }
}

std::string fmt_ret(const Sig* s, const Ctx* c) {
    char k = s ? s->ret[0] : 'L';
    switch (k) {
    case 'v': return "";
    case 'f': return fmt_double(lane<float>(c->vr[0], 0));
    case 'd': return fmt_double(lane<double>(c->vr[0], 0));
    default: { int gi = 0, fi = 0; Ctx cc = *c; return fmt_arg(k, &cc, gi, fi); }
    }
}

void add_heap(uint64_t p, uint64_t n) {
    if (!p) return;
    ThreadTrace& t = tt();
    std::lock_guard<std::mutex> l(g_mu);
    g_heap[p] = {n, "h" + t.name + "#" + std::to_string(++t.heap_n)};
}
void del_heap(uint64_t p) {
    std::lock_guard<std::mutex> l(g_mu);
    g_heap.erase(p);
}

}  // namespace

const std::string* (*g_trace_handle_name)(uint64_t addr) = nullptr;

const Sig* find_sig(const std::string& name) {
    static const std::unordered_map<std::string, const Sig*> m = [] {
        std::unordered_map<std::string, const Sig*> r;
        for (auto& s : kSigs) r[s.name] = &s;
        return r;
    }();
    auto it = m.find(name);
    return it == m.end() ? nullptr : it->second;
}

void trace_start(const std::string& out_dir) {
    g_dir = out_dir;
    mkdir(out_dir.c_str(), 0755);
    g_on = true;
}
void trace_path_alias(const std::string& prefix, const std::string& alias) { g_alias.push_back({prefix, alias}); }
void trace_image(uint64_t base, uint64_t size) { g_img_lo = base, g_img_hi = base + size; }
bool trace_on() { return g_on; }

std::string trace_child() {
    ThreadTrace& t = tt();
    return t.name + "." + std::to_string(++t.children);
}
void trace_set_thread(const std::string& name, uint64_t lo, uint64_t hi) {
    ThreadTrace& t = tt();
    std::lock_guard<std::mutex> l(g_mu);
    t.name = name, t.stack_lo = lo, t.stack_hi = hi;
}
const std::string& trace_thread() { return tt().name; }

void trace_object(uint64_t addr, uint64_t size, const std::string& name) {
    std::lock_guard<std::mutex> l(g_mu);
    g_objs[addr] = {size, "obj:" + name};
}

void trace_note(const std::string& line) {
    if (!g_on) return;
    ThreadTrace& t = tt();
    std::lock_guard<std::mutex> l(t.mu);
    t.lines.push_back(std::string(2 * t.depth, ' ') + "# " + line);
}

std::string trace_ptr(uint64_t p) {
    if (p == 0) return "NULL";
    if (p < 0x10000) return std::to_string(p);   // un entero pequeño pasado como puntero
    if (p >= g_img_lo && p < g_img_hi) return "img+" + hex(p - g_img_lo);
    if (g_trace_handle_name)
        if (const std::string* n = g_trace_handle_name(p)) return "fn:" + *n;
    {
        std::lock_guard<std::mutex> l(g_mu);
        std::string s = lookup(g_objs, p);
        if (s.empty()) s = lookup(g_heap, p);
        if (!s.empty()) return s;
    }
    ThreadTrace& t = tt();
    if (p >= t.stack_lo && p < t.stack_hi) return "stk";
    return "ext";
}

std::string trace_str(uint64_t p) {
    if (!p) return "NULL";
    std::string s;
    for (uint64_t a = p; s.size() < 4096; a++) { char ch = (char)ld<uint8_t>(a); if (!ch) break; s += ch; }
    return escape(alias_path(s));
}

TraceScope::TraceScope(Ctx* cc, const char* n) : c(cc), name(n) {
    if (!g_on) return;
    ThreadTrace& t = tt();
    active = true;
    depth = t.depth++;
    for (int i = 0; i < 4; i++) a[i] = c->x[i];
    sig = find_sig(name);
    if (nondet()) return;
    if (!sig) { args = "?"; return; }
    int gi = 0, fi = 0;
    bool pthread_fn = std::strncmp(name, "pthread_", 8) == 0;
    for (const char* a = sig->args; *a; a++) {
        if (a != sig->args) args += ", ";
        if (pthread_fn && *a == 'l') { gi++; args += "thr"; continue; }   // pthread_t: distinto en cada proceso
        args += fmt_arg(*a, c, gi, fi);
    }
    // Variádicas con formato (printf/scanf/log): el texto formateado; las demás, "...".
    if (sig->variadic && sig->fmt >= 0) {
        bool scan = std::strstr(name, "scanf") != nullptr;
        if (!scan) args += ", => " + escape(alias_path(guest_format(reinterpret_cast<const char*>(c->x[sig->fmt]), VarArgs::from_regs(c, gi, fi))), 300);
    } else if (sig->args[0] && sig->args[std::strlen(sig->args) - 1] == 'V' && sig->fmt >= 0) {
        VaListCopy v(c->x[std::strlen(sig->args) - 1]);
        args += " => " + escape(guest_format(reinterpret_cast<const char*>(c->x[sig->fmt]), VarArgs::from_va_list(v.addr())), 300);
    } else if (sig->variadic) {
        args += ", ...";
    }
}

TraceScope::~TraceScope() {
    if (!active) return;
    ThreadTrace& t = tt();
    t.depth--;
    std::string n = name;
    uint64_t r = c->x[0];
    // Heap, FILE y DIR: lo que se crea recibe un nombre lógico (los argumentos ya se escribieron).
    if (n == "malloc") add_heap(r, a[0]);
    else if (n == "calloc") add_heap(r, a[0] * a[1]);
    else if (n == "realloc") { del_heap(a[0]); add_heap(r, a[1]); }
    else if (n == "memalign") add_heap(r, a[1]);
    else if (n == "posix_memalign" && (int32_t)r == 0) add_heap(ld<uint64_t>(a[0]), a[2]);
    else if (n == "strdup" && r) add_heap(r, std::strlen(reinterpret_cast<const char*>(r)) + 1);
    else if (n == "vasprintf" && (int32_t)r >= 0) add_heap(ld<uint64_t>(a[0]), (uint32_t)r + 1);
    else if (n == "free") del_heap(a[0]);
    else if ((n == "fopen" || n == "funopen" || n == "open_memstream" || n == "opendir") && r) {
        std::string id = (n == "opendir" ? "DIR" : "FILE") + t.name + "#" + std::to_string(++t.file_n);
        std::lock_guard<std::mutex> l(g_mu);
        g_objs[r] = {8, "obj:" + id};
    } else if ((n == "fclose" || n == "closedir")) {
        std::lock_guard<std::mutex> l(g_mu);
        g_objs.erase(a[0]);
    }
    std::string line;
    if (nondet()) {
        std::lock_guard<std::mutex> l(t.mu);
        t.summary[n].count++;
        return;
    }
    std::string ret = fmt_ret(sig, c);
    if (kSignOnly.count(n)) ret = std::to_string(((int32_t)r > 0) - ((int32_t)r < 0));
    // Datos leídos: un hash del contenido (así se ve si las dos bandas leen lo mismo).
    int64_t got = n == "fread" ? (int64_t)(r * a[1]) : (n == "read" || n == "pread64" || n == "AAsset_read") ? (int64_t)r : -1;
    if (got > 0) ret += " #" + hex(fnv_bytes(n == "fread" || n == "AAsset_read" ? a[n == "AAsset_read" ? 1 : 0] : a[1], (uint64_t)got));
    if (n == "fgets" && r) ret += " " + trace_str(r);
    line = n + "(" + args + ")" + (ret.empty() ? "" : " = " + ret);
    std::lock_guard<std::mutex> lk(t.mu);
    if (kSummary.count(n)) {
        Summary& s = t.summary[n];
        s.count++;
        fnv(s.hash, line);
        return;
    }
    t.lines.push_back(std::string(2 * depth, ' ') + line);
}

// syscall(__NR_gettid) es un tid: como gettid.
bool TraceScope::nondet() const { return kNondet.count(name) || (std::strcmp(name, "syscall") == 0 && a[0] == 178); }

std::string trace_alias(const std::string& s) { return alias_path(s); }

void* trace_pre(Ctx* c, const char* name) {
    if (!g_on) return nullptr;
    return new TraceScope(c, name);
}
void trace_post(void* scope, Ctx* c) {
    if (!scope) return;
    auto* s = static_cast<TraceScope*>(scope);
    s->c = c;
    delete s;
}

void trace_flush_all(const char* why) {
    if (!g_on) return;
    std::lock_guard<std::mutex> l(g_mu);
    for (ThreadTrace* t : g_threads) {
        std::lock_guard<std::mutex> lt(t->mu);
        std::string path = g_dir + "/" + t->name + ".txt";
        FILE* f = std::fopen(path.c_str(), "w");
        if (!f) continue;
        for (auto& line : t->lines) std::fprintf(f, "%s\n", line.c_str());
        std::fprintf(f, "## fin (%s): %zu líneas\n## resumen (llamadas, hash de sus líneas)\n", why, t->lines.size());
        for (auto& [n, s] : t->summary)
            if (kNondet.count(n)) std::fprintf(f, "%s n=* (no determinista; aquí %" PRIu64 ")\n", n.c_str(), s.count);
            else std::fprintf(f, "%s n=%" PRIu64 " hash=%016" PRIx64 "\n", n.c_str(), s.count, s.hash);
        std::fclose(f);
    }
}

}  // namespace rt
