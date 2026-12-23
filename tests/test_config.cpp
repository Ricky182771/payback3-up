// test_config — el lector de port.toml: valores por defecto, cambios sueltos y errores que deben rechazarse.
#include <cstdio>
#include <fstream>
#include <stdexcept>

#include "host.hpp"

static int g_bad = 0;
static void expect(bool ok, const char* what) { if (!ok) g_bad++, std::printf("FALLA: %s\n", what); }
static void rejects(const char* text) {
    try { host::parse_config(text); } catch (const std::runtime_error&) { return; }
    g_bad++, std::printf("FALLA: se aceptó\n%s\n", text);
}
int main() {
    host::Config d = host::parse_config("");
    expect(d.width == 1280 && d.height == 720 && d.audio && d.screen == host::WINDOWED && d.textures == "bc7" && d.keys.at("adelante") == std::vector<std::string>{"W"}, "valores por defecto");
    host::Config c = host::parse_config("[ventana]\nancho = 1920 # nota\nalto = 1080\nmodo = \"sin_bordes\"\n[juego]\nidioma = \"es_MX\"\n"
                                        "[teclas]\nentrar = [\"G\", \"Return\"]\npausa = []\n[mando]\nsaltar = [\"righty-\"]\n");
    expect(c.width == 1920 && c.height == 1080 && c.screen == host::BORDERLESS && c.locale == "es_MX", "ventana e idioma");
    expect(c.keys.at("entrar").size() == 2 && c.keys.at("pausa").empty() && c.keys.at("adelante").size() == 1 && c.pad.at("saltar")[0] == "righty-", "teclas y mando");
    c = host::parse_config("[raton]\nsensibilidad = 2.5\ninvertir_y = true\n[teclas]\ndisparar = [\"Mouse Right\", \"Wheel Up\"]\n");
    expect(c.mouse_speed == 2.5f && c.mouse_invert && c.keys.at("disparar").size() == 2, "ratón");
    expect(d.hud_scale == 70 && d.help_scale == 70 && d.minimap_scale == 70 && !d.minimal_hud, "interfaz por defecto");
    c = host::parse_config("[interfaz]\nhud_escala = 5\nayuda_escala = 999\nminimapa_escala = 135\nhud_minimo = true\n");
    expect(c.hud_scale == 20 && c.help_scale == 250 && c.minimap_scale == 135 && c.minimal_hud, "interfaz: recorta lo que se sale");
    c = host::parse_config(host::set_option("[interfaz]\nhud_escala = 100  # grande\n", {"interfaz", "hud_escala", "40"}));
    expect(c.hud_scale == 40, "interfaz: guardar");
    const std::string t = "# mía\n[teclas]\nsaltar = [\"#\"]  # salto\nmapa = [\"M\"]\n\n[raton]\ninvertir_y = false\n";
    std::string u = host::set_option(t, {"teclas", "saltar", host::toml_list({"\\", "J"})});
    expect(u.find("# mía\n") == 0 && u.find("# salto") != std::string::npos && u.find("[\"#\"]") == std::string::npos, "conserva los comentarios");
    expect(host::parse_config(u).keys.at("saltar") == std::vector<std::string>{"\\", "J"}, "cambia una tecla");
    u = host::set_option(host::set_option(u, {"teclas", "radio", "[\"Y\"]"}), {"mando", "radio", "[]"});
    c = host::parse_config(u);
    expect(c.keys.at("radio")[0] == "Y" && c.pad.at("radio").empty() && c.keys.at("mapa")[0] == "M" && !c.mouse_invert, "añade opciones y secciones");
    expect(host::set_option(u, {"mando", "radio", "[]"}) == u, "repetir no cambia nada");
    rejects("[juego]\nversion = \"0.0\"\n");
    rejects("[juego]\ncalidad = \"ultra\"\n");
    rejects("[raton]\ninvertir_y = 1\n");
    rejects("[raton]\nsensibilidad = 0\n");
    rejects("[raton]\nrueda = 5\n");
    expect(host::parse_config("[raton]\nrueda = 120\n").wheel_step == 120 && host::parse_config("").wheel_step == 40, "rueda");
    rejects("[ventana]\nancho = 12\n");
    rejects("[ventana]\nmodo = \"grande\"\n");
    rejects("[ventana]\nancho = \"mil\"\n");
    rejects("[ventana]\nanchura = 1280\n");
    rejects("[juego]\nidioma = \"español\"\n");
    rejects("[interfaz]\nhud_escala = \"grande\"\n");
    rejects("[interfaz]\nhud_minimo = 1\n");
    rejects("[gpu]\nmemoria_cpu = \"mucha\"\n");
    rejects("[gpu]\ntexturas = \"dxt\"\n");
    rejects("[teclas]\nentrar = [\"NoExiste\"]\n");
    rejects("[teclas]\nbailar = [\"B\"]\n");
    rejects("[mando]\nsaltar = [\"boton9\"]\n");
    // Guardar sobre un port.toml que ya existe: en Windows el rename de C no pisa el destino y el modo de
    // ventana elegido en el menú se quedaba en port.toml.nuevo.
    const std::string tmp = "test_config_tmp.toml";
    { std::ofstream f(tmp); f << "[ventana]\nmodo = \"ventana\"\n"; }
    std::string err = host::save_options(tmp, {{"ventana", "modo", "\"sin_bordes\""}});
    host::Config saved = host::load_config(tmp);
    expect(err.empty() && saved.screen == host::BORDERLESS, "guardar sobre un fichero existente");
    std::remove(tmp.c_str());
    std::printf("config: %s\n", g_bad ? "con fallos" : "correcta");
    return g_bad != 0;
}
