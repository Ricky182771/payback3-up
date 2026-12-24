// jni.cpp — JavaVM / JNIEnv falsos (M2 tarea 8; ampliado en M3 tarea 4). Compartido PC/teléfono.
//
// Las tablas (8 entradas de JNIInvokeInterface y 233 de JNINativeInterface, en el orden de jni.h:
// runtime/jni_names.inc) contienen handles (PC) o trampolines (teléfono); todas las entradas
// llegan a jni_shim(), que sabe qué función es por su nombre (handle_name(c->pc)).
//
// Objetos Java: valores opacos deterministas (el juego los guarda en memoria y se comparan):
//   clases     0x70000000 + 0x10*i   (FindClass, por orden de primera petición; como en M2)
//   objetos    0x71000000 + 0x10*i   (instancias, String, byte[]...)
//   métodos    0x72000000 + 0x10*i   (GetMethodID / GetStaticMethodID)
//   campos     0x73000000 + 0x10*i   (GetFieldID / GetStaticFieldID)
//   NewGlobalRef(o) = o | 8; solo se cuentan referencias de búferes directos prestados.
// Llamadas a métodos Java (Call<Tipo>Method[V|A], CallStatic..., CallNonvirtual...): se
// despachan por nombre+firma contra una tabla de respuestas "offline" (values()); un método no
// listado devuelve el valor neutro de su tipo (false, 0, 0.0, null) y queda registrado.
// Campos (Configuration de GameActivity, etc.): tabla fields(); los no listados valen 0.
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "android.hpp"

namespace rt {

const std::string* handle_name(uint64_t addr);   // loader (PC) / oracle (teléfono)

namespace {

using namespace rt::android;

const char* const kVmNames[] = {
#define VM(n) n,
#define ENV(n)
#include "jni_names.inc"
#undef VM
#undef ENV
};
const char* const kEnvNames[] = {
#define VM(n)
#define ENV(n) n,
#include "jni_names.inc"
#undef VM
#undef ENV
};
constexpr int kVmN = sizeof kVmNames / sizeof *kVmNames, kEnvN = sizeof kEnvNames / sizeof *kEnvNames;
static_assert(kVmN == 8 && kEnvN == 233, "tablas JNI de jni.h");

// ---------------------------------------------------------------- respuestas "offline"
// Métodos Java por nombre y firma (la clase no importa: el juego los llama sobre su actividad).
// Los métodos del anfitrión (set_java_method) tienen prioridad sobre la tabla.
struct Value { const char* key; char type; double num; std::string str; bool is_str = false; };
const std::vector<Value>& values() {
    auto S = [](const char* k, const std::string& v) { return Value{k, 'L', 0, v, true}; };
    const Device& d = device();
    static const std::vector<Value> v = {
    // red, cuentas, anuncios y compras: nada disponible
    {"ANDROID_isOnline ()Z", 'Z', 0, ""},
    {"GMS_isSignedIn ()Z", 'Z', 0, ""},
    {"GMS_isSigningIn ()Z", 'Z', 0, ""},
    {"HW_CanPlayVideoAd ()Z", 'Z', 0, ""},
    {"HW_CanShowInterstitial ()Z", 'Z', 0, ""},
    {"HW_CanShowMoreApps ()Z", 'Z', 0, ""},
    {"GMS_haveIAPsUpdated ()Z", 'Z', 0, ""},
    {"GMS_transactionInProgress ()Z", 'Z', 0, ""},
    {"httpGet (Ljava/lang/String;)Ljava/lang/String;", 'L', 0, ""},
    // Getters cuyo valor inicial en PaybackActivity NO es el neutro (M4: con 0 en GMS_getLastInviteVariant
    // el juego cree que hay una invitación multijugador pendiente y reinicia el nivel en cada frame).
#include "java_target.inc"   // [java.valores] de targets/<versión>.toml
    S("GMS_getCurrentPlayerDisplayName ()Ljava/lang/String;", ""),
    S("GMS_getCurrentPlayerId ()Ljava/lang/String;", ""),
    S("GMS_getFriendDisplayName (I)Ljava/lang/String;", ""),
    S("GMS_getFriendPlayerID (I)Ljava/lang/String;", ""),
    S("HW_ReadKeyboardText ()Ljava/lang/String;", ""),
    // dispositivo
    S("ANDROID_getLanguage ()Ljava/lang/String;", d.language),
    S("ANDROID_getCountryCode ()Ljava/lang/String;", d.country),
    S("ANDROID_getCountry ()Ljava/lang/String;", d.country),   // 3.0.5: el mismo Java que ANDROID_getCountryCode
    {"ANDROID_isUK ()Z", 'Z', 0, ""},
    {"ANDROID_getScreenDensity ()F", 'F', d.density(), ""},
    {"ANDROID_getScreenPPI ()F", 'F', (double)d.dpi, ""},
    {"ANDROID_GetLargestScreen ()I", 'I', 0, ""},   // una sola pantalla (el Java devuelve 0)
    {"getRotationIndex ()I", 'I', 0, ""},            // ROTATION_0: pantalla nativa landscape
    // androidx.core.view.WindowInsetsCompat.Type (constantes de la biblioteca)
    {"statusBars ()I", 'I', 1, ""}, {"navigationBars ()I", 'I', 2, ""}, {"captionBar ()I", 'I', 4, ""},
    {"ime ()I", 'I', 8, ""}, {"systemGestures ()I", 'I', 16, ""}, {"mandatorySystemGestures ()I", 'I', 32, ""},
    {"tappableElement ()I", 'I', 64, ""}, {"displayCutout ()I", 'I', 128, ""},
    {"is24HourFormat (Landroid/content/Context;)Z", 'Z', 1, ""},   // formato de 24 h
};
    return v;
}
// Campos: android.content.res.Configuration (GameActivity los lee en onCreate y en cada cambio).
struct Field { const char* name; double num; };
const std::vector<Field>& fields() {
    const Device& d = device();
    static const std::vector<Field> v = {
    {"densityDpi", (double)d.dpi}, {"orientation", 2 /* ORIENTATION_LANDSCAPE */}, {"screenWidthDp", (double)d.dp(d.width)},
    {"screenHeightDp", (double)d.dp(d.height)}, {"smallestScreenWidthDp", (double)d.dp(d.height)}, {"fontScale", 1.0},
    {"screenLayout", 0x22 /* SIZE_NORMAL|LONG_YES, como AConfiguration (M4 0a) */}, {"touchscreen", 3 /* FINGER */}, {"keyboard", 1 /* NOKEYS */},
    {"keyboardHidden", 1}, {"hardKeyboardHidden", 2}, {"navigation", 1 /* NONAV */}, {"navigationHidden", 2},
    {"uiMode", 0x11 /* NORMAL | NIGHT_NO */}, {"colorMode", 0}, {"mcc", 0}, {"mnc", 0}, {"fontWeightAdjustment", 0},
    };
    return v;
}

// ---------------------------------------------------------------- estado
constexpr uint64_t kOracleJni = 0x0D010000;   // M2: misma dirección que tools/py/jni_oracle.py
uint64_t g_area = 0;
std::recursive_mutex g_mu;
std::vector<std::string> g_log, g_classes;
std::vector<JniNative> g_natives;
std::map<std::string, JavaMethod> g_host_methods;
struct JObj {
    std::string cls, str;
    std::vector<uint8_t> bytes;
    JavaBuffer direct{};
    size_t direct_refs = 0;
};
std::vector<JObj> g_objs;
struct JMember { std::string cls, name, sig; bool is_static; };
std::vector<JMember> g_methods, g_fields;

std::string hex(uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "0x%llx", (unsigned long long)v);
    return b;
}
std::string class_name(uint64_t h) {
    uint64_t i = ((h & ~8ull) - 0x70000000) / 0x10;
    return (h >> 24) == 0x70 && i < g_classes.size() ? g_classes[i] : "?";
}
uint64_t find_class(const std::string& n) {
    size_t i = 0;
    while (i < g_classes.size() && g_classes[i] != n) i++;
    if (i == g_classes.size()) {
        g_classes.push_back(n);
        trace_object(0x70000000 + 0x10 * i, 9, "class:" + n);
    }
    return 0x70000000 + 0x10 * i;
}
JObj* obj(uint64_t h) {
    uint64_t i = ((h & ~8ull) - 0x71000000) / 0x10;
    return (h >> 24) == 0x71 && i < g_objs.size() ? &g_objs[i] : nullptr;
}
uint64_t new_obj(const JObj& o) {
    g_objs.push_back(o);
    uint64_t h = 0x71000000 + 0x10 * (g_objs.size() - 1);
    std::string label = trace_alias(o.str).substr(0, 40);
    for (char& ch : label) if ((unsigned char)ch < 0x20) ch = '.';   // una llamada = una línea de traza
    trace_object(h, 9, (o.cls == "java/lang/String" ? "jstr:" + label : "jobj:" + o.cls) + "#" + std::to_string(g_objs.size() - 1));
    return h;
}
uint64_t member(std::vector<JMember>& v, uint64_t base, const char* kind, const JMember& m) {
    for (size_t i = 0; i < v.size(); i++)
        if (v[i].cls == m.cls && v[i].name == m.name && v[i].sig == m.sig && v[i].is_static == m.is_static) return base + 0x10 * i;
    v.push_back(m);
    uint64_t h = base + 0x10 * (v.size() - 1);
    trace_object(h, 9, std::string(kind) + m.cls + "." + m.name + m.sig);
    return h;
}
const JMember* method(uint64_t h) {
    uint64_t i = (h - 0x72000000) / 0x10;
    return (h >> 24) == 0x72 && i < g_methods.size() ? &g_methods[i] : nullptr;
}
const JMember* field(uint64_t h) {
    uint64_t i = (h - 0x73000000) / 0x10;
    return (h >> 24) == 0x73 && i < g_fields.size() ? &g_fields[i] : nullptr;
}

// Argumentos de un método Java según su firma, para el registro. src: '.' variádica (desde x3),
// 'V' va_list en x3, 'A' jvalue* en x3. vals: los mismos, para los métodos del anfitrión.
std::string java_args(const Ctx* c, const std::string& sig, char src, std::vector<JavaArg>& vals) {
    std::string out;
    VarArgs va = VarArgs::from_regs(c, 3, 0);
    VaListCopy* vl = nullptr;
    if (src == 'V') { vl = new VaListCopy(c->x[3]); va = VarArgs::from_va_list(vl->addr()); }
    uint64_t jv = c->x[3];
    size_t k = 1, n = 0;
    while (k < sig.size() && sig[k] != ')') {
        char t = sig[k];
        size_t start = k;
        while (sig[k] == '[') k++;
        if (sig[k] == 'L') k = sig.find(';', k);
        k++;
        bool arr = sig[start] == '[';
        if (!out.empty()) out += ", ";
        uint64_t raw = 0;
        double d = 0;
        bool fl = !arr && (t == 'F' || t == 'D');
        if (src == 'A') { raw = ld<uint64_t>(jv + 8 * n); if (t == 'F' && !arr) d = ld<float>(jv + 8 * n); else if (t == 'D') d = ld<double>(jv + 8 * n); }
        else if (fl) d = va.next_double();
        else raw = va.next_int();
        n++;
        vals.push_back({(int64_t)raw, d, ""});
        if (fl) { char b[40]; std::snprintf(b, sizeof b, "%g", d); out += b; }
        else if (arr || t == 'L') {
            JObj* o = obj(raw);
            if (o) vals.back().s = o->str;
            out += o && o->cls == "java/lang/String" ? "\"" + o->str + "\"" : raw ? trace_ptr(raw) : "null";
        } else if (t == 'Z') out += raw & 0xff ? "true" : "false";
        else out += std::to_string((int64_t)(t == 'J' ? (int64_t)raw : (int32_t)raw));
    }
    delete vl;
    return out;
}

// Call<Tipo>Method*: valor de la tabla o neutro.
std::map<std::string, int> g_java_calls;   // método y resultado -> veces (OUT/jni.txt)
void call_java(Ctx* c, const std::string& fn) {
    bool is_static = fn.rfind("CallStatic", 0) == 0;
    char src = fn.back() == 'V' ? 'V' : fn.back() == 'A' ? 'A' : '.';
    const JMember* m = method(c->x[2]);
    std::string key = m ? m->name + " " + m->sig : "?";
    char rt_ = m ? m->sig[m->sig.find(')') + 1] : 'V';
    const Value* v = nullptr;
    for (auto& e : values()) if (key == e.key) v = &e;
    std::vector<JavaArg> vals;
    std::string args = m ? java_args(c, m->sig, src, vals) : "";
    Value host;
    if (auto it = g_host_methods.find(key); it != g_host_methods.end()) {
        JavaResult hr = it->second(vals);
        host = {"", rt_, hr.num, hr.str, rt_ == 'L'};
        v = &host;
    }
    uint64_t r = 0;
    double d = 0;
    std::string shown;
    if (v && v->is_str) { r = new_obj({"java/lang/String", v->str, {}}); shown = "\"" + v->str + "\""; }
    else if (v) { d = v->num; r = (uint64_t)(int64_t)v->num; }
    if (rt_ == 'F') retf(c, (float)d);
    else if (rt_ == 'D') retd(c, d);
    else ret(c, rt_ == 'V' ? 0 : r);
    if (shown.empty()) {
        if (rt_ == 'F' || rt_ == 'D') { char b[40]; std::snprintf(b, sizeof b, "%g", d); shown = b; }
        else if (rt_ == 'Z') shown = r ? "true" : "false";
        else if (rt_ == 'L' || rt_ == '[') shown = "null";
        else if (rt_ != 'V') shown = std::to_string((int64_t)r);
    }
    g_java_calls[key + (rt_ == 'V' ? "" : " = " + shown) + (v || rt_ == 'V' ? "" : "  [neutro]")]++;
    trace_note(std::string("java ") + (is_static ? "static " : "") + (m ? m->cls + "." + m->name + m->sig : "?") + "(" +
               args + ")" + (rt_ == 'V' ? "" : " = " + shown) + (v || rt_ == 'V' ? "" : "  [neutro]"));
}

void field_get(Ctx* c, const std::string& fn) {
    const JMember* f = field(c->x[2]);
    double v = 0;
    bool found = false;
    if (f) for (auto& e : fields()) if (f->name == e.name) v = e.num, found = true;
    if (fn.find("Float") != std::string::npos) retf(c, (float)v);
    else if (fn.find("Double") != std::string::npos) retd(c, v);
    else ret(c, fn.find("Object") != std::string::npos ? 0 : (uint64_t)(int64_t)v);
    trace_note("java campo " + (f ? f->cls + "." + f->name + " " + f->sig : "?") + " = " + std::to_string(v) + (found ? "" : "  [neutro]"));
}

void jni_shim(Ctx* c) {
    const std::string* full = handle_name(c->pc);
    std::string fn = full ? full->substr(full->find("::") + 2) : "?";
    std::lock_guard<std::recursive_mutex> l(g_mu);
    std::string line = fn + "(";
    uint64_t r = 0;
    bool logged = true;   // formato M2 en jni_log (lo compara la prueba de JNI_OnLoad)
    if (fn == "GetEnv") {   // (vm, void** penv, version)
        st<uint64_t>(c->x[1], g_area + 0x10);
        line += hex(c->x[2]);
    } else if (fn == "AttachCurrentThread" || fn == "AttachCurrentThreadAsDaemon") {
        st<uint64_t>(c->x[1], g_area + 0x10);
    } else if (fn == "FindClass") {   // (env, const char* name)
        std::string n = cstr(c->x[1]);
        r = find_class(n);
        line += "\"" + n + "\"";
    } else if (fn == "NewGlobalRef" || fn == "NewLocalRef" || fn == "NewWeakGlobalRef") {
        if (JObj* o = obj(c->x[1]); o && o->direct_refs) ++o->direct_refs;
        r = c->x[1] ? c->x[1] | 8 : 0;
        line += hex(c->x[1]);
    } else if (fn == "RegisterNatives") {   // (env, jclass, const JNINativeMethod* m, jint n)
        line += class_name(c->x[1]) + ", " + std::to_string((int32_t)c->x[3]);
        for (int32_t k = 0; k < (int32_t)c->x[3]; k++) {
            uint64_t m = c->x[2] + 24 * (uint64_t)k;   // {const char* name; const char* signature; void* fnPtr;}
            JniNative nat{class_name(c->x[1]), cstr(ld<uint64_t>(m)), cstr(ld<uint64_t>(m + 8)), ld<uint64_t>(m + 16)};
            line += ", {" + nat.name + ", " + nat.sig + ", " + hex(nat.fn - g_base) + "}";
            g_natives.push_back(nat);
        }
    } else {
        logged = false;
        line += hex(c->x[1]) + ", " + hex(c->x[2]) + ", " + hex(c->x[3]);
        // ---- M3: el resto de la interfaz que usa GameActivity y el juego
        if (fn == "GetJavaVM") st<uint64_t>(c->x[1], g_area);
        else if (fn == "GetVersion") r = 0x10006;
        else if (fn == "GetMethodID" || fn == "GetStaticMethodID")
            r = member(g_methods, 0x72000000, "mid:", {class_name(c->x[1]), cstr(c->x[2]), cstr(c->x[3]), fn[3] == 'S'});
        else if (fn == "GetFieldID" || fn == "GetStaticFieldID")
            r = member(g_fields, 0x73000000, "fid:", {class_name(c->x[1]), cstr(c->x[2]), cstr(c->x[3]), fn[3] == 'S'});
        else if (fn.rfind("Call", 0) == 0) { call_java(c, fn); g_log.push_back(line + ")"); return; }
        else if ((fn.rfind("Get", 0) == 0 || fn.rfind("GetStatic", 0) == 0) && fn.size() > 5 && fn.compare(fn.size() - 5, 5, "Field") == 0) {
            field_get(c, fn); g_log.push_back(line + ")"); return;
        } else if (fn.rfind("Set", 0) == 0 && fn.size() > 5 && fn.compare(fn.size() - 5, 5, "Field") == 0) {
            trace_note("java campo escrito (ignorado)");
        } else if (fn == "GetObjectClass") {
            JObj* o = obj(c->x[1]);
            r = find_class(o ? o->cls : "java/lang/Object");
        } else if (fn == "IsSameObject") r = (c->x[1] | 8) == (c->x[2] | 8);
        else if (fn == "IsInstanceOf") r = 1;
        else if (fn == "NewStringUTF") r = new_obj({"java/lang/String", cstr(c->x[1]), {}});
        else if (fn == "GetStringUTFChars" || fn == "GetStringCritical" || fn == "GetStringChars") {
            JObj* o = obj(c->x[1]);
            std::string s = o ? o->str : "";
            char* p = static_cast<char*>(std::malloc(s.size() + 1));   // se libera en Release*
            std::memcpy(p, s.c_str(), s.size() + 1);
            if (c->x[2]) st<uint8_t>(c->x[2], 1);   // isCopy
            r = reinterpret_cast<uint64_t>(p);
        } else if (fn == "ReleaseStringUTFChars" || fn == "ReleaseStringCritical" || fn == "ReleaseStringChars") std::free(reinterpret_cast<void*>(c->x[2]));
        else if (fn == "GetStringUTFLength" || fn == "GetStringLength") { JObj* o = obj(c->x[1]); r = o ? o->str.size() : 0; }
        else if (fn == "GetStringUTFRegion") {   // (env, str, start, len, buf)
            JObj* o = obj(c->x[1]);
            std::string s = o ? o->str.substr((size_t)c->x[2], (size_t)c->x[3]) : "";
            std::memcpy(reinterpret_cast<void*>(c->x[4]), s.c_str(), s.size() + 1);
        } else if (fn == "GetArrayLength") { JObj* o = obj(c->x[1]); r = o ? o->bytes.size() : 0; }
        else if (fn == "NewByteArray") r = new_obj({"[B", "", std::vector<uint8_t>((size_t)(int32_t)c->x[1])});
        else if (fn == "GetByteArrayElements" || fn == "GetPrimitiveArrayCritical") {
            JObj* o = obj(c->x[1]);
            r = o ? reinterpret_cast<uint64_t>(o->bytes.data()) : 0;
        } else if (fn == "GetByteArrayRegion" || fn == "SetByteArrayRegion") {   // (env, arr, start, len, buf)
            JObj* o = obj(c->x[1]);
            if (o && c->x[2] + c->x[3] <= o->bytes.size()) {
                void* buf = reinterpret_cast<void*>(c->x[4]);
                if (fn[0] == 'G') std::memcpy(buf, o->bytes.data() + c->x[2], c->x[3]);
                else std::memcpy(o->bytes.data() + c->x[2], buf, c->x[3]);
            }
        } else if (fn == "NewObject" || fn == "NewObjectV" || fn == "NewObjectA") r = new_obj({class_name(c->x[1]), "", {}});
        else if (fn == "NewDirectByteBuffer") {
            if (c->x[1] && c->x[2] <= INT32_MAX)
                r = new_obj({"java/nio/DirectByteBuffer", "", {}, {reinterpret_cast<const uint8_t*>(c->x[1]), (size_t)c->x[2]}, 1});
        } else if (fn == "GetDirectBufferAddress" || fn == "GetDirectBufferCapacity") {
            const JavaBuffer buffer = java_buffer(c->x[1]);
            r = fn == "GetDirectBufferAddress" ? reinterpret_cast<uint64_t>(buffer.data) : buffer.data ? buffer.size : UINT64_MAX;
        } else if (fn == "DeleteLocalRef" || fn == "DeleteGlobalRef" || fn == "DeleteWeakGlobalRef") {
            if (JObj* o = obj(c->x[1]); o && o->direct_refs && !--o->direct_refs) o->direct = {};
        } else if (fn == "PushLocalFrame" || fn == "EnsureLocalCapacity") r = 0;
        else if (fn == "PopLocalFrame") r = c->x[1];
        else if (fn == "ExceptionCheck" || fn == "ExceptionOccurred") r = 0;
        else if (fn == "ExceptionClear" ||
                 fn == "ExceptionDescribe" || fn == "ReleaseByteArrayElements" || fn == "ReleasePrimitiveArrayCritical" ||
                 fn == "DetachCurrentThread") r = 0;
        else trace_note("JNI sin implementar: " + fn + " (devuelve 0)");
    }
    if (logged || true) g_log.push_back(line + ") = " + hex(r));
    c->x[0] = r;
}

}  // namespace

uint64_t jni_vm() {
    std::lock_guard<std::recursive_mutex> l(g_mu);
    if (g_area) return g_area;
    void* want = g_oracle_layout ? reinterpret_cast<void*>(kOracleJni) : nullptr;
    void* p = mmap(want, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | (want ? MAP_FIXED_NOREPLACE : 0), -1, 0);
    if (p == MAP_FAILED || (want && p != want)) { std::perror("rt: mmap JNI"); std::abort(); }
    g_area = reinterpret_cast<uint64_t>(p);
    st<uint64_t>(g_area, g_area + 0x100);
    st<uint64_t>(g_area + 0x10, g_area + 0x200);
    trace_object(g_area, 8, "JavaVM");
    trace_object(g_area + 0x10, 8, "JNIEnv");
    // Mismo orden de creación de handles que jni_oracle.py: primero VM, luego Env. Las
    // entradas reservadas quedan a NULL, como en ART.
    for (int i = 0; i < kVmN; i++)
        if (std::strncmp(kVmNames[i], "reserved", 8)) st<uint64_t>(g_area + 0x100 + 8 * i, register_handle(std::string("JavaVM::") + kVmNames[i], jni_shim));
    for (int i = 0; i < kEnvN; i++)
        if (std::strncmp(kEnvNames[i], "reserved", 8)) st<uint64_t>(g_area + 0x200 + 8 * i, register_handle(std::string("JNIEnv::") + kEnvNames[i], jni_shim));
    return g_area;
}
const std::vector<JniNative>& jni_natives() { return g_natives; }
const std::vector<std::string>& jni_log() { return g_log; }
std::string java_calls() {
    std::lock_guard<std::recursive_mutex> l(g_mu);
    std::string s;
    for (auto& [k, n] : g_java_calls) s += std::to_string(n) + "\t" + k + "\n";
    return s;
}

namespace android {

JavaBuffer java_buffer(uint64_t ref) {
    std::lock_guard<std::recursive_mutex> l(g_mu);
    const JObj* o = obj(ref);
    return o ? o->direct : JavaBuffer{};
}
Device& device() {
    static Device d;
    return d;
}
void set_java_method(const std::string& key, JavaMethod f) {
    std::lock_guard<std::recursive_mutex> l(g_mu);
    g_host_methods[key] = std::move(f);
}
uint64_t jni_vm() { return rt::jni_vm(); }
uint64_t jni_env() { return rt::jni_vm() + 0x10; }
uint64_t java_object(const std::string& cls) {
    std::lock_guard<std::recursive_mutex> l(g_mu);
    find_class(cls);
    return new_obj({cls, "", {}});
}
uint64_t java_string(const std::string& s) {
    std::lock_guard<std::recursive_mutex> l(g_mu);
    return new_obj({"java/lang/String", s, {}});
}
}  // namespace android

}  // namespace rt
