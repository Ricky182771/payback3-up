// config.cpp — ~/.config/payback3/port.toml (M5, tarea 6). Cada opción está explicada en kDefault, que es
// también el fichero que se crea la primera vez.
#include <sys/stat.h>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

#include "android/android.hpp"
#include "host.hpp"
#include "target.hpp"

namespace host {
const char* const kScreenNames[3] = {"ventana", "completa", "sin_bordes"};
namespace {

const char kDefault[] = R"(# Payback 3 recompilado: configuración del port. Lo que falte vale lo que se ve aquí.

[ventana]
ancho = 1280                # tamaño de la ventana en píxeles
alto = 720
escala_render = 1.0         # de 0.5 a 2.0. Con 1.0 el juego conserva su resolución dinámica habitual
modo = "ventana"            # "ventana", "completa" (a ancho x alto, ampliada al monitor) o "sin_bordes" (a la resolución
                            # del monitor). También en Opciones > Gráficos
dpi = 0                     # 0: el que corresponde a la resolución (720p -> 320, 1080p -> 480); cambia el tamaño de toda
                            # la interfaz, menús incluidos. Para el HUD, mejor [interfaz]
pausa_sin_foco = true       # pausa el juego y calla el sonido al cambiar de ventana

# Tamaños en % del que elige el juego para un teléfono, de 20 a 250. También en Opciones > Controles.
[interfaz]
hud_escala = 70             # lo que hay en pantalla durante la partida, con las etiquetas de las teclas
ayuda_escala = 70           # el panel de controles (F1)
minimapa_escala = 70        # el minimapa, aparte del resto del HUD
hud_minimo = false          # true: sin el botón de pausa ni los del vehículo (salir, sirena, radio, luces...); las teclas siguen

[juego]
version = "auto"            # con varias versiones del juego preparadas, cuál abre scripts/jugar.sh, p. ej. "3.0.5"; "auto" = la
                            # del .so que se le dé o, sin él, la más nueva
idioma = "en_US"            # idioma y país que ve el juego, p. ej. "es_MX"
calidad = "menu"            # gráficos al arrancar: "menu" = lo elegido en Opciones > Gráficos (lo guarda el juego),
                            # "auto" = el juego los baja si no llega a los fps pedidos, "alta" o "baja" = fijos
memoria_mb = 3906           # MemTotal que ve el juego. < 4096: su modo de poca memoria; < 3235: se niega a arrancar.
                            # Con 4096 o más carga las texturas al doble de resolución: 1 GB más de GPU con "bc7" y más de
                            # 3,9 GB con "astc_emulado" (no cabe en 6 GB). A 1280x720 no se nota.

[gpu]
texturas = "bc7"            # la GPU de PC no lee las texturas ASTC del juego: "bc7" las convierte (caché en ~/.cache/payback3),
                            # "astc_emulado" lo deja al driver (1 GB más de GPU), "rgba8" sin comprimir (depuración)
limite_mb = 2600            # el juego recibe "sin memoria" al pasar de aquí; protege al escritorio. Con "bc7" usa unos 900
memoria_cpu = "all"         # memoria que la CPU ve con caché: "0" como la elige el juego, "read" solo la que lee, "all"

[audio]
activado = true

[radio]
fuente = "juego"
volumen = 100
carpeta = ""               # vacía: carpeta Música del sistema
incluir_subcarpetas = true
orden = "alfabetico"       # o "aleatorio"
carpetas_estaciones = []
nombres_estaciones = []    # en el mismo orden, vacío: nombre de la carpeta

[raton]
sensibilidad = 1.0          # giro de la cámara: 1.0 son 360 grados cada 5760 puntos del ratón
invertir_y = false
rueda = 40                  # con una lista abierta (AIR DROP, BUY AMMO), lo que la desplaza cada paso de la rueda, en puntos
                            # de la interfaz (a 720p, 2 píxeles cada uno), de 10 a 400

# Teclas por su posición en un teclado US (nombres de SDL: "W", "Space", "Left Shift", "Up"...), botones del
# ratón ("Mouse Left", "Mouse Right", "Mouse Middle", "Mouse X1", "Mouse X2") y rueda ("Wheel Up", "Wheel Down").
# Jugando, el ratón mueve la cámara; en los menús es el puntero.
[teclas]
adelante = ["W"]            # a pie, andar; en vehículo, acelerar
atras = ["S"]               # en vehículo, frenar y marcha atrás
izquierda = ["A"]
derecha = ["D"]
acelerar = []               # como adelante, pero solo en vehículo; a pie dispara (para el gatillo del mando)
frenar = []
disparar = ["Mouse Left", "Left Ctrl"]
apuntar = ["Mouse Right"]   # apunta sin disparar
saltar = ["Space"]          # en helicóptero y avión, subir
bajar = ["Left Shift"]      # en helicóptero y avión, bajar
entrar = ["E", "Return"]    # subir al vehículo cercano o bajar
interactuar = ["F"]         # reclutar gente, aceptar eventos y lo demás que sale con un icono en el mundo
arma = ["Q", "Wheel Down"]  # siguiente arma
arma_anterior = ["Wheel Up"]
mapa = ["M"]
claxon = ["H"]              # claxon o sirena
radio = ["R"]               # siguiente emisora
asiento = ["X"]             # cambiar de asiento
encargo = ["T"]             # trabajo del vehículo (taxi, policía...)
especial = ["G"]            # función propia del vehículo (lanzar el dron, soltar la carga...) y segunda opción de un icono
extra1 = ["1"]              # otros botones que tienen algunos vehículos
extra2 = ["2"]
extra3 = ["3"]
reaparecer = ["Backspace"]  # en las carreras, volver al punto de control (destruye el vehículo)
pausa = ["Escape"]          # pausa, y volver en los menús
ayuda = ["F1"]              # enseña u oculta los controles
solo_mapa = ["Tab"]         # en la pausa: el mapa solo, sin menú (y volver)
cursor = ["Left Alt"]       # mientras se pulsa, suelta el ratón para usar el puntero durante la partida
perspectiva = ["V"]         # siguiente vista de la cámara a pie o en vehículo
camara_izquierda = ["Left"]
camara_derecha = ["Right"]
camara_arriba = ["Up"]
camara_abajo = ["Down"]

# Controles con el modo Foto abierto.
foto_adelante = ["W"]
foto_atras = ["S"]
foto_izquierda = ["A"]
foto_derecha = ["D"]
foto_bajar = ["Q"]
foto_subir = ["E"]
foto_rapido = ["Left Shift"]
foto_lento = ["Left Ctrl"]
foto_mirar_izquierda = []
foto_mirar_derecha = []
foto_mirar_arriba = []
foto_mirar_abajo = []
foto_zoom_mas = ["Wheel Up"]
foto_zoom_menos = ["Wheel Down"]
foto_ajuste_siguiente = ["Tab"]
foto_ajuste_anterior = []
foto_ajuste_mas = ["Right"]
foto_ajuste_menos = ["Left"]
foto_interfaz = ["H"]
foto_guardar = ["Return"]
foto_salir = ["Escape"]
foto_cursor = ["Left Alt"]

# Botones (a, b, x, y, leftshoulder, dpup, start...), gatillos (lefttrigger, righttrigger) o medio eje (leftx+).
[mando]
adelante = ["lefty-"]
atras = ["lefty+"]
izquierda = ["leftx-"]
derecha = ["leftx+"]
acelerar = ["righttrigger"]
frenar = ["lefttrigger"]    # a pie, apuntar
disparar = ["rightshoulder"]
apuntar = []
saltar = ["a"]
bajar = ["b"]
entrar = ["y"]
interactuar = ["x"]
arma = ["leftshoulder"]
arma_anterior = []
mapa = ["back"]
claxon = ["leftstick"]
radio = ["dpdown"]
asiento = ["rightstick"]
encargo = ["dpup"]
especial = ["dpleft"]
extra1 = ["dpright"]
extra2 = []
extra3 = []
reaparecer = []
pausa = ["start"]
ayuda = []
solo_mapa = ["y"]
cursor = []
perspectiva = []
camara_izquierda = ["rightx-"]
camara_derecha = ["rightx+"]
camara_arriba = ["righty-"]
camara_abajo = ["righty+"]
foto_adelante = ["lefty-"]
foto_atras = ["lefty+"]
foto_izquierda = ["leftx-"]
foto_derecha = ["leftx+"]
foto_bajar = ["lefttrigger"]
foto_subir = ["righttrigger"]
foto_rapido = ["rightshoulder"]
foto_lento = ["leftshoulder"]
foto_mirar_izquierda = ["rightx-"]
foto_mirar_derecha = ["rightx+"]
foto_mirar_arriba = ["righty-"]
foto_mirar_abajo = ["righty+"]
foto_zoom_mas = []
foto_zoom_menos = []
foto_ajuste_siguiente = ["dpdown"]
foto_ajuste_anterior = ["dpup"]
foto_ajuste_mas = ["dpright"]
foto_ajuste_menos = ["dpleft"]
foto_interfaz = ["x"]
foto_guardar = ["a"]
foto_salir = ["b"]
foto_cursor = []
)";

struct Parser {
    std::map<std::string, std::vector<std::string>> kv;
    int line = 0;
    [[noreturn]] void fail(const std::string& m) const { throw std::runtime_error("línea " + std::to_string(line) + ": " + m); }
    static void ws(const std::string& s, size_t& i) { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r')) i++; }
    std::string value(const std::string& s, size_t& i) const {
        ws(s, i);
        std::string v;
        if (i < s.size() && s[i] == '"') {
            for (i++; i < s.size() && s[i] != '"'; i++) {
                if (s[i] == '\\' && i + 1 < s.size()) i++;
                v += s[i];
            }
            if (i++ >= s.size()) fail("falta la comilla final");
        } else {
            while (i < s.size() && (std::isalnum((unsigned char)s[i]) || s[i] == '-' || s[i] == '_' || s[i] == '.')) v += s[i++];
            if (v.empty()) fail("falta el valor");
        }
        return v;
    }
    explicit Parser(const std::string& text) {
        std::istringstream in(text);
        std::string s, sec;
        while (std::getline(in, s)) {
            line++;
            size_t i = 0;
            ws(s, i);
            if (i >= s.size() || s[i] == '#') continue;
            if (s[i] == '[') {
                size_t e = s.find(']', i);
                if (e == std::string::npos) fail("falta ]");
                sec = s.substr(i + 1, e - i - 1) + ".";
                continue;
            }
            size_t eq = s.find('=', i);
            if (eq == std::string::npos) fail("se esperaba clave = valor");
            std::string k = s.substr(i, eq - i);
            while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.pop_back();
            i = eq + 1;
            ws(s, i);
            std::vector<std::string> v;
            if (i < s.size() && s[i] == '[') {
                i++;
                for (ws(s, i); i < s.size() && s[i] != ']'; ws(s, i)) {
                    v.push_back(value(s, i));
                    ws(s, i);
                    if (i < s.size() && s[i] == ',') i++;
                }
                if (i++ >= s.size()) fail("falta ]");
            } else v.push_back(value(s, i));
            ws(s, i);
            if (i < s.size() && s[i] != '#') fail("sobra texto tras el valor");
            kv[sec + k] = v;
        }
    }
};

int to_int(const std::string& k, const std::string& v, int lo, int hi) {
    char* e = nullptr;
    long n = std::strtol(v.c_str(), &e, 10);
    if (!e || *e || n < lo || n > hi) throw std::runtime_error(k + ": se esperaba un entero entre " + std::to_string(lo) + " y " + std::to_string(hi));
    return (int)n;
}
float to_float(const std::string& k, const std::string& v, float lo, float hi) {
    char* e = nullptr;
    float f = std::strtof(v.c_str(), &e);
    if (!e || *e || !(f >= lo && f <= hi)) throw std::runtime_error(k + ": se esperaba un número entre " + std::to_string(lo) + " y " + std::to_string(hi));
    return f;
}
int to_percent(const std::string& k, const std::string& v) {
    const int n = to_int(k, v, INT_MIN, INT_MAX), r = std::clamp(n, kMinScale, kMaxScale);
    if (r != n) rt::android::log("port.toml: " + k + " = " + v + " está fuera de " + std::to_string(kMinScale) + " a " + std::to_string(kMaxScale) + "; se usa " + std::to_string(r));
    return r;
}
bool to_bool(const std::string& k, const std::string& v) {
    if (v != "true" && v != "false") throw std::runtime_error(k + ": se esperaba true o false");
    return v == "true";
}

}  // namespace

int dpi_for(int w, int h) {
    int s = std::min(w, h);
    return s >= 1440 ? 640 : s >= 1080 ? 480 : s >= 720 ? 320 : 240;   // xxxhdpi, xxhdpi, xhdpi, hdpi
}

namespace {
void check_bindings(const std::string& k, const std::vector<std::string>& v, bool keys) {
    for (const std::string& n : v) {
        bool half = !n.empty() && (n.back() == '+' || n.back() == '-');
        static const std::set<std::string> mouse = {"Mouse Left", "Mouse Right", "Mouse Middle", "Mouse X1", "Mouse X2", "Wheel Up", "Wheel Down"};
        bool ok = keys ? mouse.count(n) || SDL_GetScancodeFromName(n.c_str()) != SDL_SCANCODE_UNKNOWN
                  : half ? SDL_GetGamepadAxisFromString(n.substr(0, n.size() - 1).c_str()) != SDL_GAMEPAD_AXIS_INVALID
                         : SDL_GetGamepadButtonFromString(n.c_str()) != SDL_GAMEPAD_BUTTON_INVALID ||
                               SDL_GetGamepadAxisFromString(n.c_str()) != SDL_GAMEPAD_AXIS_INVALID;
        if (!ok) throw std::runtime_error(k + ": no existe \"" + n + "\"");
    }
}
void apply_config(Config& c, const std::string& text, bool defaults) {
    for (auto& [k, v] : Parser(text).kv) {
        const std::string s = v.empty() ? std::string() : v[0];
        const size_t dot = k.find('.');
        const std::string sec = k.substr(0, dot), name = dot == std::string::npos ? "" : k.substr(dot + 1);
        if (k == "ventana.ancho") c.width = to_int(k, s, 640, 7680);
        else if (k == "ventana.alto") c.height = to_int(k, s, 360, 4320);
        else if (k == "ventana.escala_render") c.render_scale = to_float(k, s, 0.5f, 2.0f);
        else if (k == "ventana.modo") {
            const auto m = std::find(std::begin(kScreenNames), std::end(kScreenNames), s);
            if (m == std::end(kScreenNames)) throw std::runtime_error(k + ": \"ventana\", \"completa\" o \"sin_bordes\"");
            c.screen = (int)(m - kScreenNames);
        }
        else if (k == "ventana.dpi") c.dpi = to_int(k, s, 0, 960);
        else if (k == "ventana.pausa_sin_foco") c.pause_on_focus_loss = to_bool(k, s);
        else if (k == "juego.version") {
            if (s != "auto" && s != g::kVersion) throw std::runtime_error("juego.version = \"" + s + "\", pero este programa es el de la " + g::kVersion + ": usa scripts/jugar.sh");
        }
        else if (k == "juego.idioma") c.locale = s;
        else if (k == "juego.calidad") c.quality = s;
        else if (k == "juego.memoria_mb") c.mem_mb = to_int(k, s, 3235, 65536);
        else if (k == "gpu.texturas") c.textures = s;
        else if (k == "gpu.limite_mb") c.gpu_mb = to_int(k, s, 512, 65536);
        else if (k == "gpu.memoria_cpu") c.cached = s;
        else if (k == "raton.sensibilidad") c.mouse_speed = to_float(k, s, 0.05f, 20);
        else if (k == "raton.invertir_y") c.mouse_invert = to_bool(k, s);
        else if (k == "raton.rueda") c.wheel_step = to_int(k, s, 10, 400);   // menos: el arrastre se parece a un toque y elige una fila
        else if (k == "interfaz.hud_escala") c.hud_scale = to_percent(k, s);
        else if (k == "interfaz.ayuda_escala") c.help_scale = to_percent(k, s);
        else if (k == "interfaz.minimapa_escala") c.minimap_scale = to_percent(k, s);
        else if (k == "interfaz.hud_minimo") c.minimal_hud = to_bool(k, s);
        else if (k == "audio.activado") c.audio = to_bool(k, s);
        else if (k == "radio.fuente") {
            const auto& names = radio::source_names;
            const auto at = std::ranges::find(names, s);
            if (at == std::end(names)) throw std::runtime_error(k + ": \"juego\", \"local\" o \"estaciones\"");
            c.radio.source = static_cast<radio::Source>(at - std::begin(names));
        }
        else if (k == "radio.volumen") c.radio.volume = to_int(k, s, 0, 100);
        else if (k == "radio.carpeta") c.radio.folder = s;
        else if (k == "radio.incluir_subcarpetas") c.radio.recursive = to_bool(k, s);
        else if (k == "radio.orden") {
            if (s != "alfabetico" && s != "aleatorio") throw std::runtime_error(k + ": \"alfabetico\" o \"aleatorio\"");
            c.radio.shuffle = s == "aleatorio";
        }
        else if (k == "radio.carpetas_estaciones") c.radio.station_folders = v;
        else if (k == "radio.nombres_estaciones") c.radio.station_names = v;
        else if ((sec == "teclas" || sec == "mando") && (defaults || c.keys.count(name))) {
            check_bindings(k, v, sec == "teclas");
            (sec == "teclas" ? c.keys : c.pad)[name] = v;
        } else throw std::runtime_error("opción desconocida: " + k);
    }
}
}  // namespace

Config parse_config(const std::string& text) {
    Config c;
    apply_config(c, kDefault, true);
    apply_config(c, text, false);
    if (c.locale.size() != 5 || c.locale[2] != '_') throw std::runtime_error("juego.idioma: se esperaba algo como \"es_MX\"");
    if (c.quality != "menu" && c.quality != "auto" && c.quality != "alta" && c.quality != "baja") throw std::runtime_error("juego.calidad: \"menu\", \"auto\", \"alta\" o \"baja\"");
    if (c.cached != "0" && c.cached != "read" && c.cached != "all") throw std::runtime_error("gpu.memoria_cpu: \"0\", \"read\" o \"all\"");
    if (c.textures != "bc7" && c.textures != "astc_emulado" && c.textures != "rgba8") throw std::runtime_error("gpu.texturas: \"bc7\", \"astc_emulado\" o \"rgba8\"");
    return c;
}

Config load_config(const std::string& path) {
    std::string text;   // vacío: los valores por defecto
    if (!path.empty() && path != "/dev/null") {
        std::ifstream in(path);
        if (in) {
            std::stringstream ss;
            ss << in.rdbuf();
            text = ss.str();
        } else {
            for (size_t i = 1; (i = path.find('/', i)) != std::string::npos; i++) mkdir(path.substr(0, i).c_str(), 0755);
            std::ofstream(path) << kDefault;
        }
    }
    Config c = parse_config(text);
    if (path != "/dev/null") c.path = path;
    // El entorno manda sobre el fichero: los guiones de medida fijan así sus condiciones.
    setenv("PB3_MEMTOTAL_KB", std::to_string(c.mem_mb * 1024).c_str(), 0);
    setenv("PB3_VRAM_MB", std::to_string(c.gpu_mb).c_str(), 0);
    setenv("PB3_VK_CACHED", c.cached.c_str(), 0);
    setenv("PB3_TEXTURAS", c.textures.c_str(), 0);
    if (const char* r = std::getenv("PB3_RES"); r && std::sscanf(r, "%dx%d", &c.width, &c.height) != 2) throw std::runtime_error("PB3_RES: ANCHOxALTO");
    if (const char* q = std::getenv("PB3_CALIDAD")) c.quality = q;
    if (const char* l = std::getenv("PB3_LOCALE")) c.locale = l;
    if (const char* p = std::getenv("PB3_PAUSE")) c.pause_on_focus_loss = *p == '1';
    if (const char* a = std::getenv("PB3_AUDIO")) c.audio = *a == '1';
    return c;
}

std::string toml_list(const std::vector<std::string>& v) {
    std::string s;
    for (auto& x : v) {
        s += s.empty() ? "\"" : ", \"";
        for (char c : x) { if (c == '"' || c == '\\') s += '\\'; s += c; }
        s += '"';
    }
    return "[" + s + "]";
}

std::string set_option(const std::string& text, const Option& o) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string s; std::getline(in, s);) lines.push_back(s);
    std::string sec;
    size_t last = std::string::npos;   // última línea con contenido de la sección
    for (size_t n = 0; n < lines.size(); n++) {
        std::string& s = lines[n];
        size_t i = 0;
        Parser::ws(s, i);
        if (i >= s.size() || s[i] == '#') continue;
        if (s[i] == '[') sec = s.substr(i + 1, s.find(']', i) - i - 1);
        if (sec != o.section) continue;
        last = n;
        size_t e = s.find_first_of(" \t=", i);
        if (s[i] == '[' || s.substr(i, e - i) != o.key) continue;
        // El comentario empieza en el primer # que no está entre comillas: "#" también es el nombre de una tecla.
        size_t h = s.find('=') + 1;
        for (bool quoted = false; h < s.size() && (quoted || s[h] != '#'); h++) {
            if (quoted && s[h] == '\\') h++;
            else if (s[h] == '"') quoted = !quoted;
        }
        std::string note = h < s.size() ? s.substr(h) : "", line = o.key + " = " + o.value;
        if (!note.empty()) line.resize(std::max(line.size() + 1, std::min<size_t>(h, 28)), ' ');
        s = line + note;
        last = std::string::npos - 1;
        break;
    }
    const std::string added = o.key + " = " + o.value;
    if (last == std::string::npos) lines.insert(lines.end(), {"", "[" + o.section + "]", added});
    else if (last < lines.size()) lines.insert(lines.begin() + (long)last + 1, added);
    std::string out;
    for (auto& s : lines) out += s + "\n";
    return out;
}

std::string save_options(const std::string& path, const std::vector<Option>& o) {
    if (path.empty()) return "";
    std::ifstream in(path);
    if (!in) return "no se puede leer " + path;
    std::stringstream ss;
    ss << in.rdbuf();
    std::string text = ss.str();
    for (auto& x : o) text = set_option(text, x);
    const std::string tmp = path + ".nuevo";   // si algo falla a medias, el fichero del usuario sigue entero
    std::ofstream out(tmp);
    out << text;
    out.close();
    if (!out || std::rename(tmp.c_str(), path.c_str())) return "no se puede escribir " + path;
    return "";
}

}  // namespace host
