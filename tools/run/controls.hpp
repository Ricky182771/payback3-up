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

struct Action { const char* name; int when; const char *en, *es; };
inline constexpr Action kActions[] = {
    {"adelante", ANY | PAUSE, "Forward", "Adelante"}, {"atras", ANY | PAUSE, "Back", "Atrás"},
    {"izquierda", ANY | PAUSE, "Left", "Izquierda"}, {"derecha", ANY | PAUSE, "Right", "Derecha"},
    {"disparar", ANY, "Shoot", "Disparar"}, {"apuntar", ANY, "Aim", "Apuntar"}, {"arma", ANY, "Next weapon", "Arma siguiente"},
    {"arma_anterior", ANY, "Previous weapon", "Arma anterior"}, {"saltar", WALK, "Jump", "Saltar"},
    {"subir", AIR, "Climb", "Subir"}, {"bajar", AIR, "Descend", "Bajar"}, {"entrar", ANY, "Get in / out", "Subir o salir del vehículo"},
    {"interactuar", ANY, "Interact", "Interactuar"}, {"acelerar", LAND, "Accelerate", "Acelerar"},
    {"frenar", LAND, "Brake", "Frenar"}, {"asiento", RIDE, "Change seat", "Cambiar de asiento"},
    {"claxon", RIDE, "Horn / siren", "Claxon / sirena"}, {"radio", RIDE, "Next station", "Otra emisora"},
    {"encargo", RIDE, "Vehicle job", "Trabajo del vehículo"}, {"especial", ANY, "Special", "Especial"},
    {"extra1", RIDE, "Extra 1", "Extra 1"}, {"extra2", RIDE, "Extra 2", "Extra 2"}, {"extra3", RIDE, "Extra 3", "Extra 3"},
    {"reaparecer", RIDE, "Respawn (races)", "Reaparecer (carreras)"}, {"mapa", ANY, "Map", "Mapa"},
    {"solo_mapa", PAUSE, "Map only (pause)", "Solo mapa (pausa)"},
    {"pausa", ANY, "Pause", "Pausa"}, {"ayuda", ANY | PHOTO, "Show controls", "Ver los controles"},
    {"cursor", ANY, "Free the mouse", "Soltar el ratón"},
    {"perspectiva", ANY, "Change viewpoint", "Cambiar perspectiva"},
    {"camara_izquierda", ANY | PAUSE, "Look left", "Mirar a la izquierda"}, {"camara_derecha", ANY | PAUSE, "Look right", "Mirar a la derecha"},
    {"camara_arriba", ANY | PAUSE, "Look up", "Mirar arriba"}, {"camara_abajo", ANY | PAUSE, "Look down", "Mirar abajo"},
    {"foto_adelante", PHOTO, "Photo: forward", "Foto: adelante"}, {"foto_atras", PHOTO, "Photo: back", "Foto: atrás"},
    {"foto_izquierda", PHOTO, "Photo: move left", "Foto: mover a la izquierda"},
    {"foto_derecha", PHOTO, "Photo: move right", "Foto: mover a la derecha"},
    {"foto_bajar", PHOTO, "Photo: descend", "Foto: bajar"}, {"foto_subir", PHOTO, "Photo: ascend", "Foto: subir"},
    {"foto_rapido", PHOTO, "Photo: move faster", "Foto: movimiento rápido"}, {"foto_lento", PHOTO, "Photo: move slower", "Foto: movimiento lento"},
    {"foto_mirar_izquierda", PHOTO, "Photo: look left", "Foto: mirar a la izquierda"},
    {"foto_mirar_derecha", PHOTO, "Photo: look right", "Foto: mirar a la derecha"},
    {"foto_mirar_arriba", PHOTO, "Photo: look up", "Foto: mirar arriba"}, {"foto_mirar_abajo", PHOTO, "Photo: look down", "Foto: mirar abajo"},
    {"foto_zoom_mas", PHOTO, "Photo: zoom in", "Foto: acercar"}, {"foto_zoom_menos", PHOTO, "Photo: zoom out", "Foto: alejar"},
    {"foto_ajuste_siguiente", PHOTO, "Photo: next adjustment", "Foto: ajuste siguiente"},
    {"foto_ajuste_anterior", PHOTO, "Photo: previous adjustment", "Foto: ajuste anterior"},
    {"foto_ajuste_mas", PHOTO, "Photo: increase adjustment", "Foto: aumentar ajuste"},
    {"foto_ajuste_menos", PHOTO, "Photo: decrease adjustment", "Foto: reducir ajuste"},
    {"foto_interfaz", PHOTO, "Photo: toggle interface", "Foto: mostrar u ocultar interfaz"},
    {"foto_guardar", PHOTO, "Photo: save", "Foto: guardar"}, {"foto_salir", PHOTO, "Photo: exit", "Foto: salir"},
    {"foto_cursor", PHOTO, "Photo: free the mouse", "Foto: soltar el ratón"},
};
inline constexpr int kN = (int)std::size(kActions);

}  // namespace host
