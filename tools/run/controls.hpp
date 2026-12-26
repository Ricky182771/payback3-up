// Acciones disponibles en cada página de control y en port.toml.
#pragma once

#include <iterator>

namespace host {

enum class ControlContext { foot, ground, air, photo, pause, count };
inline constexpr auto kContextCount = static_cast<int>(ControlContext::count);
inline constexpr const char* kContextSections[kContextCount] = {"a_pie", "terrestre", "aeronave", "foto", "pausa"};
constexpr int context_bit(ControlContext context) { return 1 << static_cast<int>(context); }
inline constexpr int WALK = context_bit(ControlContext::foot), LAND = context_bit(ControlContext::ground),
    AIR = context_bit(ControlContext::air), PHOTO = context_bit(ControlContext::photo), PAUSE = context_bit(ControlContext::pause),
    RIDE = LAND | AIR, ANY = WALK | RIDE;

struct Action { const char* name; int when; const char *en, *es, *keys, *pad; };
inline constexpr Action kActions[] = {
    {"adelante", ANY | PAUSE, "Forward", "Adelante", R"(["W"])", R"(["lefty-"])"}, {"atras", ANY | PAUSE, "Back", "Atrás", R"(["S"])", R"(["lefty+"])"},
    {"izquierda", ANY | PAUSE, "Left", "Izquierda", R"(["A"])", R"(["leftx-"])"}, {"derecha", ANY | PAUSE, "Right", "Derecha", R"(["D"])", R"(["leftx+"])"},
    {"disparar", ANY, "Shoot", "Disparar", R"(["Mouse Left", "Left Ctrl"])", R"(["rightshoulder"])"}, {"apuntar", ANY, "Aim", "Apuntar", R"(["Mouse Right"])", R"([])"}, {"arma", ANY, "Next weapon", "Arma siguiente", R"(["Q", "Wheel Down"])", R"(["leftshoulder"])"},
    {"arma_anterior", ANY, "Previous weapon", "Arma anterior", R"(["Wheel Up"])", R"([])"}, {"saltar", WALK, "Jump", "Saltar", R"(["Space"])", R"(["a"])"},
    {"subir", AIR, "Climb", "Subir", nullptr, nullptr}, {"bajar", AIR, "Descend", "Bajar", R"(["Left Shift"])", R"(["b"])"}, {"entrar", ANY, "Get in / out", "Subir o salir del vehículo", R"(["E", "Return"])", R"(["y"])"},
    {"interactuar", ANY, "Interact", "Interactuar", R"(["F"])", R"(["x"])"}, {"acelerar", LAND, "Accelerate", "Acelerar", R"([])", R"(["righttrigger"])"},
    {"frenar", LAND, "Brake", "Frenar", R"([])", R"(["lefttrigger"])"}, {"asiento", RIDE, "Change seat", "Cambiar de asiento", R"(["X"])", R"(["rightstick"])"},
    {"claxon", RIDE, "Horn / siren", "Claxon / sirena", R"(["H"])", R"(["leftstick"])"}, {"radio", RIDE, "Next station", "Otra emisora", R"(["R"])", R"(["dpdown"])"},
    {"encargo", RIDE, "Vehicle job", "Trabajo del vehículo", R"(["T"])", R"(["dpup"])"}, {"especial", ANY, "Special / second button", "Especial / segundo botón", R"(["G"])", R"(["dpleft"])"},
    {"extra1", RIDE, "Extra 1", "Extra 1", R"(["1"])", R"(["dpright"])"}, {"extra2", RIDE, "Extra 2", "Extra 2", R"(["2"])", R"([])"}, {"extra3", RIDE, "Extra 3", "Extra 3", R"(["3"])", R"([])"},
    {"reaparecer", RIDE, "Respawn (races)", "Reaparecer (carreras)", R"(["Backspace"])", R"([])"}, {"mapa", ANY, "Map", "Mapa", R"(["M"])", R"(["back"])"},
    {"solo_mapa", PAUSE, "Map only (pause)", "Solo mapa (pausa)", R"(["Tab"])", R"(["y"])"},
    {"pausa", ANY, "Pause", "Pausa", R"(["Escape"])", R"(["start"])"}, {"ayuda", ANY | PHOTO, "Show controls", "Ver los controles", R"(["F1"])", R"([])"},
    {"cursor", ANY, "Free the mouse", "Soltar el ratón", R"(["Left Alt"])", R"([])"},
    {"perspectiva", ANY, "Change viewpoint", "Cambiar perspectiva", R"(["V"])", R"([])"},
    {"camara_izquierda", ANY | PAUSE, "Look left", "Mirar a la izquierda", R"(["Left"])", R"(["rightx-"])"}, {"camara_derecha", ANY | PAUSE, "Look right", "Mirar a la derecha", R"(["Right"])", R"(["rightx+"])"},
    {"camara_arriba", ANY | PAUSE, "Look up", "Mirar arriba", R"(["Up"])", R"(["righty-"])"}, {"camara_abajo", ANY | PAUSE, "Look down", "Mirar abajo", R"(["Down"])", R"(["righty+"])"},
    {"foto_adelante", PHOTO, "Photo: forward", "Foto: adelante", R"(["W"])", R"(["lefty-"])"}, {"foto_atras", PHOTO, "Photo: back", "Foto: atrás", R"(["S"])", R"(["lefty+"])"},
    {"foto_izquierda", PHOTO, "Photo: move left", "Foto: mover a la izquierda", R"(["A"])", R"(["leftx-"])"},
    {"foto_derecha", PHOTO, "Photo: move right", "Foto: mover a la derecha", R"(["D"])", R"(["leftx+"])"},
    {"foto_bajar", PHOTO, "Photo: descend", "Foto: bajar", R"(["Q"])", R"(["lefttrigger"])"}, {"foto_subir", PHOTO, "Photo: ascend", "Foto: subir", R"(["E"])", R"(["righttrigger"])"},
    {"foto_rapido", PHOTO, "Photo: move faster", "Foto: movimiento rápido", R"(["Left Shift"])", R"(["rightshoulder"])"}, {"foto_lento", PHOTO, "Photo: move slower", "Foto: movimiento lento", R"(["Left Ctrl"])", R"(["leftshoulder"])"},
    {"foto_mirar_izquierda", PHOTO, "Photo: look left", "Foto: mirar a la izquierda", R"([])", R"(["rightx-"])"},
    {"foto_mirar_derecha", PHOTO, "Photo: look right", "Foto: mirar a la derecha", R"([])", R"(["rightx+"])"},
    {"foto_mirar_arriba", PHOTO, "Photo: look up", "Foto: mirar arriba", R"([])", R"(["righty-"])"}, {"foto_mirar_abajo", PHOTO, "Photo: look down", "Foto: mirar abajo", R"([])", R"(["righty+"])"},
    {"foto_zoom_mas", PHOTO, "Photo: zoom in", "Foto: acercar", R"(["Wheel Up"])", R"([])"}, {"foto_zoom_menos", PHOTO, "Photo: zoom out", "Foto: alejar", R"(["Wheel Down"])", R"([])"},
    {"foto_ajuste_siguiente", PHOTO, "Photo: next adjustment", "Foto: ajuste siguiente", R"(["Tab"])", R"(["dpdown"])"},
    {"foto_ajuste_anterior", PHOTO, "Photo: previous adjustment", "Foto: ajuste anterior", R"([])", R"(["dpup"])"},
    {"foto_ajuste_mas", PHOTO, "Photo: increase adjustment", "Foto: aumentar ajuste", R"(["Right"])", R"(["dpright"])"},
    {"foto_ajuste_menos", PHOTO, "Photo: decrease adjustment", "Foto: reducir ajuste", R"(["Left"])", R"(["dpleft"])"},
    {"foto_interfaz", PHOTO, "Photo: toggle interface", "Foto: mostrar u ocultar interfaz", R"(["H"])", R"(["x"])"},
    {"foto_guardar", PHOTO, "Photo: save", "Foto: guardar", R"(["Return"])", R"(["a"])"}, {"foto_salir", PHOTO, "Photo: exit", "Foto: salir", R"(["Escape"])", R"(["b"])"},
    {"foto_cursor", PHOTO, "Photo: free the mouse", "Foto: soltar el ratón", R"(["Left Alt"])", R"([])"},
};
inline constexpr int kN = (int)std::size(kActions);

}  // namespace host
