// config.cpp — ~/.config/payback3/port.toml (M5, tarea 6). Cada opción está explicada en kDefault, que es
// también el fichero que se crea la primera vez.
#include <sys/stat.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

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
# resolucion_render = "auto" # auto, 480p, 540p, 720p, 900p, 1080p, 1440p, 1800p, 2160p o personalizada
                            # si falta o es "personalizada", se usa escala_render
render_configurada = true   # la elección de Opciones > Gráficos: true usa el preset, false usa la resolución normal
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
dispositivo = "auto"       # auto: prefiere GPU dedicada; también nombre exacto, UUID o "software" (Linux)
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
# [teclas] y [mando] dan la base. Las secciones .a_pie, .terrestre, .aeronave, .foto y .pausa
# pueden cambiar una acción en ese contexto. Por ejemplo, [teclas.terrestre] con frenar = ["Space"].
# En aeronaves, subir hereda saltar. A pie, el mando suma los valores de acelerar a disparar
# y de frenar a apuntar, salvo que se indique disparar o apuntar en [mando.a_pie].
[teclas]
adelante = ["W"]            # a pie, andar; en vehículo, acelerar
atras = ["S"]               # en vehículo, frenar y marcha atrás
izquierda = ["A"]
derecha = ["D"]
acelerar = []               # acelerar y frenar en vehículos terrestres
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
especial = ["G"]            # segundo botón (otro asiento, intercambio de munición...) o función propia del vehículo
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
frenar = ["lefttrigger"]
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

struct Value {
    size_t begin, end;
    std::vector<std::string> items;
    std::vector<std::string_view> comments;
};

struct Entry {
    std::string section, key;
    size_t end;
    std::optional<Value> value;
};

struct Parser {
    const std::string& text;
    size_t pos = 0;
    int line = 1;
    std::string section;

    explicit Parser(const std::string& s) : text(s) {}
    [[noreturn]] void fail(const std::string& m) const { throw std::runtime_error("línea " + std::to_string(line) + ": " + m); }
    char peek() const { return pos < text.size() ? text[pos] : '\0'; }
    void ws() { while (peek() == ' ' || peek() == '\t' || peek() == '\r') pos++; }
    void next_line() {
        size_t end = text.find('\n', pos);
        pos = end == std::string::npos ? text.size() : end + 1;
        line++;
    }
    void array_ws(Value& value) {
        ws();
        while (peek() == '#' || peek() == '\n') {
            size_t start = pos;
            next_line();
            if (text[start] == '#') {
                size_t end = pos;
                while (text[end - 1] == '\n' || text[end - 1] == '\r') end--;
                value.comments.emplace_back(text.data() + start, end - start);
            }
            ws();
        }
    }
    std::string item() {
        std::string v;
        if (peek() == '"') {
            for (pos++; pos < text.size() && peek() != '"' && peek() != '\n'; pos++) {
                if (peek() == '\\' && pos + 1 < text.size() && text[pos + 1] != '\n') pos++;
                v += peek();
            }
            if (peek() != '"') fail("falta la comilla final");
            pos++;
        } else {
            while (std::isalnum((unsigned char)peek()) || peek() == '-' || peek() == '_' || peek() == '.') v += text[pos++];
            if (v.empty()) fail("falta el valor");
        }
        return v;
    }
    Value read_value() {
        ws();
        Value value{pos, pos, {}, {}};
        if (peek() == '[') {
            pos++;
            array_ws(value);
            while (pos < text.size() && peek() != ']') {
                value.items.push_back(item());
                array_ws(value);
                if (peek() == ']' || pos == text.size()) break;
                if (peek() != ',') fail("se esperaba , o ]");
                pos++;
                array_ws(value);
            }
            if (peek() != ']') fail("falta ]");
            pos++;
        } else value.items.push_back(item());
        value.end = pos;
        ws();
        if (pos < text.size() && peek() != '#' && peek() != '\n') fail("sobra texto tras el valor");
        return value;
    }
    bool next(Entry& entry) {
        ws();
        while (peek() == '#' || peek() == '\n') {
            next_line();
            ws();
        }
        if (pos == text.size()) return false;

        const size_t eol = text.find('\n', pos);
        if (peek() == '[') {
            size_t end = text.find(']', pos);
            if (end == std::string::npos || end > eol) fail("falta ]");
            section = text.substr(pos + 1, end - pos - 1);
            entry = {section, {}, 0, std::nullopt};
        } else {
            size_t eq = text.find('=', pos);
            if (eq == std::string::npos || eq > eol) fail("se esperaba clave = valor");
            std::string key = text.substr(pos, eq - pos);
            key.resize(key.find_last_not_of(" \t") + 1);
            pos = eq + 1;
            entry = {section, std::move(key), 0, read_value()};
        }
        next_line();
        entry.end = pos;
        return true;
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

RenderPlan render_plan(uint32_t width, uint32_t height, uint32_t fixed_height, float scale) {
    if (fixed_height) {
        if (fixed_height == height) return {width, height, 1.0f, false};
        const uint32_t scaled_width = std::max<uint64_t>(2, 2 * ((uint64_t(width) * fixed_height + height) / (2ull * height)));
        const bool blit = fixed_height > height;
        return {scaled_width, fixed_height, blit ? 1.0f : static_cast<float>(fixed_height) / height, blit};
    }
    if (scale > 1.0f) {
        const auto even = [scale](uint32_t n) { return 2 * static_cast<uint32_t>(std::lround(n * static_cast<double>(scale) / 2)); };
        return {even(width), even(height), 1.0f, true};
    }
    return {width, height, scale < 1.0f ? scale : 0.0f, false};
}

std::string binding_section(ControlContext context, bool key) {
    return std::string(key ? "teclas." : "mando.") + kContextSections[static_cast<int>(context)];
}

const std::vector<std::string>& Config::bindings(ControlContext context, bool key, std::string_view action) const {
    const auto& map = controls[static_cast<int>(context)][key ? 0 : 1];
    const auto it = map.find(action);
    static const std::vector<std::string> empty;
    return it == map.end() ? empty : it->second;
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
bool apply_controls(Config& c, const std::string& section, const std::string& name, const std::string& k,
                    const std::vector<std::string>& values, bool defaults) {
    if ((section == "teclas" || section == "mando") && (defaults || c.keys.contains(name))) {
        const bool key = section == "teclas";
        check_bindings(k, values, key);
        (key ? c.keys : c.pad)[name] = values;
        return true;
    }
    if (!section.starts_with("teclas.") && !section.starts_with("mando.")) return false;
    const bool key = section.starts_with("teclas.");
    for (int i = 0; i < kContextCount; ++i) {
        const auto context = static_cast<ControlContext>(i);
        if (section != binding_section(context, key)) continue;
        for (const auto& action : kActions) {
            if (name != action.name || !(action.when & context_bit(context))) continue;
            check_bindings(k, values, key);
            c.controls[i][key ? 0 : 1][name] = values;
            return true;
        }
    }
    return false;
}
void inherit_controls(Config& c) {
    for (int i = 0; i < kContextCount; ++i) {
        const auto context = static_cast<ControlContext>(i);
        for (const auto& action : kActions) {
            if (!(action.when & context_bit(context))) continue;
            const std::string_view name = action.name;
            const char* legacy = name == "subir" ? "saltar" : action.name;
            c.controls[i][0].try_emplace(action.name, c.keys.at(legacy));
            auto values = c.pad.at(legacy);
            if (context == ControlContext::foot && (name == "disparar" || name == "apuntar")) {
                for (const auto& binding : c.pad.at(name == "disparar" ? "acelerar" : "frenar"))
                    if (std::ranges::find(values, binding) == values.end()) values.push_back(binding);
            }
            c.controls[i][1].try_emplace(action.name, std::move(values));
        }
    }
}
void apply_config(Config& c, const std::string& text, bool defaults) {
    std::map<std::string, std::vector<std::string>> options;
    Parser parser(text);
    for (Entry entry; parser.next(entry);) {
        if (entry.value) {
            std::string key = entry.section.empty() ? entry.key : entry.section + "." + entry.key;
            if (key == "ventana.resolucion_render" && text[entry.value->begin] != '"')
                throw std::runtime_error(key + ": se esperaba un preset entre comillas");
            if (key == "gpu.dispositivo" && text[entry.value->begin] != '"')
                throw std::runtime_error(key + ": se esperaba un nombre o UUID entre comillas");
            options[std::move(key)] = std::move(entry.value->items);
        }
    }
    const auto resolution = options.extract("ventana.resolucion_render");
    for (auto& [k, v] : options) {
        const std::string s = v.empty() ? std::string() : v[0];
        const size_t dot = k.rfind('.');
        const std::string sec = k.substr(0, dot), name = dot == std::string::npos ? "" : k.substr(dot + 1);
        if (k == "ventana.ancho") c.width = to_int(k, s, 640, 7680);
        else if (k == "ventana.alto") c.height = to_int(k, s, 360, 4320);
        else if (k == "ventana.escala_render") c.render_scale = to_float(k, s, 0.5f, 2.0f);
        else if (k == "ventana.render_configurada") c.render_configured = to_bool(k, s);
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
        else if (k == "gpu.dispositivo") {
            if (s.empty()) throw std::runtime_error(k + ": se esperaba auto, software, un nombre o un UUID");
            c.gpu_device = s;
        }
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
        else if (!apply_controls(c, sec, name, k, v, defaults)) throw std::runtime_error("opción desconocida: " + k);
    }
    if (resolution) {
        const auto& name = resolution.mapped().front();
        if (name == "auto") c.render_scale = 1.0f;
        else if (name != "personalizada") {
            const auto preset = std::ranges::find_if(kRenderHeights, [&](auto height) { return name == std::to_string(height) + "p"; });
            if (preset == kRenderHeights.end()) throw std::runtime_error("ventana.resolucion_render: preset desconocido: " + name);
            c.render_height = *preset;
        }
    }
}
}  // namespace

Config parse_config(const std::string& text) {
    Config c;
    apply_config(c, kDefault, true);
    apply_config(c, text, false);
    inherit_controls(c);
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
            for (size_t i = 1; (i = path.find_first_of("/\\", i)) != std::string::npos; i++) mkdir(path.substr(0, i).c_str(), 0755);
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
    Parser parser(text);
    std::optional<Value> current;
    size_t section_end = std::string::npos;
    for (Entry entry; parser.next(entry);) {
        if (entry.section != o.section) continue;
        section_end = entry.end;
        if (entry.value && entry.key == o.key) current = std::move(entry.value);
    }
    const size_t lf = text.find('\n');
    const std::string newline = lf != std::string::npos && lf > 0 && text[lf - 1] == '\r' ? "\r\n" : "\n";
    std::string out = text;
    if (current) {
        const Value updated = Parser(o.value).read_value();
        const std::string_view previous(text.data() + current->begin, current->end - current->begin);
        if (previous == o.value) return out;
        std::string replacement = o.value;
        if (previous.front() == '[' && o.value[updated.begin] == '[') {
            // El menú vuelve a enviar incluso las asignaciones que no cambiaron.
            if (current->items == updated.items) return out;
            if (previous.find('\n') != std::string_view::npos) {
                replacement = "[" + newline;
                for (std::string_view comment : current->comments) {
                    replacement += "    ";
                    replacement += comment;
                    replacement += newline;
                }
                if (!updated.items.empty())
                    replacement += "    " + o.value.substr(updated.begin + 1, updated.end - updated.begin - 2) + newline;
                replacement += ']';
            }
        }
        out.replace(current->begin, previous.size(), replacement);
        return out;
    }

    std::string added = o.key + " = " + o.value + newline;
    if (section_end == std::string::npos) {
        section_end = text.size();
        added = newline + "[" + o.section + "]" + newline + added;
    }
    if (section_end > 0 && text[section_end - 1] != '\n') added.insert(0, newline);
    out.insert(section_end, added);
    return out;
}

std::string save_options(const std::string& path, const std::vector<Option>& o) {
    if (path.empty()) return "";
    std::string text;
    {
        std::ifstream in(path);
        if (!in) return "no se puede leer " + path;
        std::stringstream ss;
        ss << in.rdbuf();
        text = ss.str();
    }
    try {
        for (auto& x : o) text = set_option(text, x);
    } catch (const std::runtime_error& err) {
        return err.what();
    }
    const std::string tmp = path + ".nuevo";   // si algo falla a medias, el fichero del usuario sigue entero
    std::ofstream out(tmp);
    out << text;
    out.close();
    if (!out) return "no se puede escribir " + path;
#ifdef _WIN32
    // El rename de C no pisa un fichero existente en Windows (falla con EEXIST): el .nuevo se quedaba
    // huérfano y port.toml no se actualizaba nunca.
    if (!MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(tmp.c_str());
        return "no se puede escribir " + path;
    }
#else
    if (std::rename(tmp.c_str(), path.c_str())) return "no se puede escribir " + path;
#endif
    return "";
}

}  // namespace host
