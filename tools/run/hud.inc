// hud.inc — la interfaz del juego, adaptada a PC (parte de input.cpp, dentro de su namespace):
//   * la tecla de cada acción junto a su icono, y un panel con los controles en vez de los avisos táctiles;
//   * las frases que hablan de tocar la pantalla, con la tecla que toca;
//   * Opciones > Controles: cambiar teclas y botones. Los menús del juego son tablas; aquí se le da otra.

enum { WALK = 1, RIDE = 2, ANY = WALK | RIDE, MENU = 4, PHOTO = 8 };   // las acciones de contextos distintos pueden compartir tecla
struct Action { const char* name; int when; const char *en, *es; };
const Action kActions[] = {
    {"adelante", ANY, "Forward", "Adelante"}, {"atras", ANY, "Back", "Atrás"},
    {"izquierda", ANY, "Left", "Izquierda"}, {"derecha", ANY, "Right", "Derecha"},
    {"disparar", ANY, "Shoot", "Disparar"}, {"apuntar", ANY, "Aim", "Apuntar"}, {"arma", ANY, "Next weapon", "Arma siguiente"},
    {"arma_anterior", ANY, "Previous weapon", "Arma anterior"}, {"saltar", ANY, "Jump / fly up", "Saltar / subir"},
    {"bajar", RIDE, "Fly down", "Bajar (volando)"}, {"entrar", ANY, "Get in / out", "Subir o salir del vehículo"},
    {"interactuar", ANY, "Interact", "Interactuar"}, {"acelerar", RIDE, "Accelerate", "Acelerar"},
    {"frenar", RIDE, "Brake", "Frenar"}, {"asiento", RIDE, "Change seat", "Cambiar de asiento"},
    {"claxon", RIDE, "Horn / siren", "Claxon / sirena"}, {"radio", RIDE, "Next station", "Otra emisora"},
    {"encargo", RIDE, "Vehicle job", "Trabajo del vehículo"}, {"especial", ANY, "Special", "Especial"},
    {"extra1", RIDE, "Extra 1", "Extra 1"}, {"extra2", RIDE, "Extra 2", "Extra 2"}, {"extra3", RIDE, "Extra 3", "Extra 3"},
    {"reaparecer", RIDE, "Respawn (races)", "Reaparecer (carreras)"}, {"mapa", ANY, "Map", "Mapa"},
    {"solo_mapa", MENU, "Map only (pause)", "Solo mapa (pausa)"},
    {"pausa", ANY, "Pause", "Pausa"}, {"ayuda", ANY | PHOTO, "Show controls", "Ver los controles"},
    {"cursor", ANY, "Free the mouse", "Soltar el ratón"},
    {"perspectiva", ANY, "Change viewpoint", "Cambiar perspectiva"},
    {"camara_izquierda", ANY, "Look left", "Mirar a la izquierda"}, {"camara_derecha", ANY, "Look right", "Mirar a la derecha"},
    {"camara_arriba", ANY, "Look up", "Mirar arriba"}, {"camara_abajo", ANY, "Look down", "Mirar abajo"},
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
constexpr int kN = (int)std::size(kActions);

bool g_pad_last = false;                            // lo último que se usó fue el mando: se enseñan sus botones
struct { int dev = -1, action = 0; } g_capture;     // acción que espera tecla; dev: 0 teclado y ratón, 1 mando
std::atomic<bool> g_dirty{false};                   // hay cambios que guardar en port.toml
std::atomic<bool> g_screen_dirty{false};            // ha cambiado el modo de ventana
std::atomic<int> g_wheel{0};                        // rueda del ratón sobre un menú
// Opciones > Controles, en orden.
enum { kRowKeys = 1, kRowPad, kRowSpeed, kRowInvert, kRowHudSize, kRowHelpSize, kRowMapSize, kRowMinimal, kRowResetHud, kRowReset, kRowEnd };

bool spanish() { return g_cfg.locale.compare(0, 2, "es") == 0; }
const char* tr(const char* en, const char* es) { return spanish() ? es : en; }

// Nombre corto de una tecla o un botón. Los que faltan se enseñan con su nombre de SDL.
std::string key_label(const std::string& k) {
    static const struct { const char *k, *en, *es; } names[] = {
        {"Mouse Left", "LMB", "Clic izq."}, {"Mouse Right", "RMB", "Clic der."}, {"Mouse Middle", "MMB", "Clic rueda"},
        {"Mouse X1", "Mouse 4", "Ratón 4"}, {"Mouse X2", "Mouse 5", "Ratón 5"},
        {"Wheel Up", "Wheel up", "Rueda arriba"}, {"Wheel Down", "Wheel down", "Rueda abajo"},
        {"Left Ctrl", "Ctrl", "Ctrl"}, {"Left Shift", "Shift", "Mayús"}, {"Left Alt", "Alt", "Alt"},
        {"Space", "Space", "Espacio"}, {"Return", "Enter", "Intro"}, {"Escape", "Esc", "Esc"}, {"Backspace", "Bksp", "Retr."},
        {"Left", "Left", "Izquierda"}, {"Right", "Right", "Derecha"}, {"Up", "Up", "Arriba"}, {"Down", "Down", "Abajo"},
        {"a", "A", "A"}, {"b", "B", "B"}, {"x", "X", "X"}, {"y", "Y", "Y"}, {"back", "Back", "Back"}, {"start", "Start", "Start"},
        {"leftshoulder", "LB", "LB"}, {"rightshoulder", "RB", "RB"}, {"lefttrigger", "LT", "LT"}, {"righttrigger", "RT", "RT"},
        {"leftstick", "L3", "L3"}, {"rightstick", "R3", "R3"},
        {"dpup", "D-pad up", "Cruceta arriba"}, {"dpdown", "D-pad down", "Cruceta abajo"},
        {"dpleft", "D-pad left", "Cruceta izq."}, {"dpright", "D-pad right", "Cruceta der."},
        {"leftx-", "LS left", "Stick izq. izq."}, {"leftx+", "LS right", "Stick izq. der."},
        {"lefty-", "LS up", "Stick izq. arriba"}, {"lefty+", "LS down", "Stick izq. abajo"},
        {"rightx-", "RS left", "Stick der. izq."}, {"rightx+", "RS right", "Stick der. der."},
        {"righty-", "RS up", "Stick der. arriba"}, {"righty+", "RS down", "Stick der. abajo"},
    };
    for (auto& n : names) if (k == n.k) return tr(n.en, n.es);
    return k;
}
std::string action_key(const char* action) {   // con g_in_mu
    auto& b = binds(!g_pad_last, action);
    return b.empty() ? "-" : key_label(b[0]);
}

// ---- frases. Las del port empiezan en kOwn; las del juego que hablan de tocar se cambian (solo inglés y español).
enum : uint32_t { kOwn = 0x9000, kLabel = kOwn, kKeyText = kOwn + 0x100, kPadText = kOwn + 0x200,
                  kTxKeyboard = kOwn + 0x300, kTxPad, kTxMouseSpeed, kTxReset, kTxScreen, kTxWindowed, kTxFullscreen, kTxBorderless,
                  kTxHudSize, kTxHelpSize, kTxMapSize, kTxMinimal, kTxResetHud,
                  kTxMusicSource, kTxGameRadio, kTxLocalMusic, kTxStations, kTxMusicVolume, kTxStationStatus, kTxStationBlank,
                  kTxStationEntry = kOwn + 0x400 };
std::vector<std::string> g_station_text;
// Escritas para el port (M8): no copian el texto del juego; scripts/auditar_paquete.sh lo comprueba.
const struct { uint32_t id; const char *en, *es; } kTouchPhrases[] = {   // {acción} = su tecla
    {g::txSwapSeat, "Press {asiento} to take the wheel", "Pulsa {asiento} para ponerte al volante"},
    {g::txGetOut, "{entrar} lets you leave a vehicle", "Para salir de un vehículo, pulsa {entrar}"},
    {g::txOpenMap, "Open the map with {mapa}, mark a weapons store and restock", "Abre el mapa con {mapa}, marca una tienda de armas y repón balas"},
    {g::txRecruit, "Recruit followers with {interactuar} when you are near them", "Recluta seguidores con {interactuar} cuando estés cerca"},
    {g::txDrive, "Up at the right, under your gun, you can read which vehicle this is; the icons beside it tell the key for each of its "
            "functions.\n\nSteer with {adelante}, {atras}, {izquierda} and {derecha}.\n\nFire with {disparar}.\n\nLeave it with {entrar}.",
            "Arriba, a la derecha y bajo el arma, se lee qué vehículo es; los iconos de al lado dicen qué tecla activa cada "
            "función.\n\nConduce con {adelante}, {atras}, {izquierda} y {derecha}.\n\nDispara con {disparar}.\n\nSal con {entrar}."},
    {g::txTank, "A tank is yours!\n\nDrive it with {adelante}, {atras}, {izquierda} and {derecha}.\n\nTurn the camera to aim and press {disparar} to fire.",
            "¡Un tanque para ti!\n\nMuévelo con {adelante}, {atras}, {izquierda} y {derecha}.\n\nApunta moviendo la cámara; dispara con {disparar}."},
    {g::txWeapon, "The gun you hold is the one labelled up at the right. {arma} switches to the next.",
            "El arma que llevas aparece por su nombre arriba, a la derecha. {arma} pasa a la siguiente."},
    {g::txNearVehicle, "Next to a vehicle, {entrar} lets you climb in.\n\nVehicles beat running on foot and shield you from gunfire.\n\nSome have extra tricks!",
            "Junto a un vehículo, {entrar} te sube a él.\n\nEn vehículo vas más deprisa que a pie y te cubre de los disparos.\n\n¡Algunos tienen funciones extra!"},
    {g::txMiniMap, "The small map up at the left marks enemies red, allies blue and you white. {mapa} opens the big map.\n\nThe 3D view follows that colour code.",
            "El mapa pequeño (arriba, a la izquierda) pinta en rojo a los enemigos, en azul a los aliados y en blanco a ti. {mapa} abre "
            "el mapa grande.\n\nLa vista 3D sigue ese código de colores."},
    {g::txAnyKey, "Press any key to continue...", "Pulsa una tecla para seguir..."},
    {g::txWeaponB, "Your active gun stands out up at the right. {arma} switches to the next.",
            "El arma activa se ve marcada arriba, a la derecha. {arma} pasa a la siguiente."},
    {g::txStranded, "No vehicle? Pause the game, pick the air drop icon (upper left), a vehicle and the spot to drop it, then confirm.",
             "¿Sin vehículo? En la pausa, elige el icono de entrega aérea (arriba, a la izquierda), un vehículo y el sitio en que lo quieres."},
};
// Los textos del juego llevan un byte por letra (Latin-1); los de este fichero son UTF-8.
std::string latin1(const std::string& u) {
    std::string s;
    for (size_t i = 0; i < u.size(); i++) {
        const unsigned char c = (unsigned char)u[i];
        if (c < 0x80) s += (char)c;
        else if ((c == 0xc2 || c == 0xc3) && i + 1 < u.size()) s += (char)((c & 3) << 6 | (u[++i] & 0x3f));
        else if (c >= 0xc0) s += '?';   // fuera de Latin-1; los bytes de continuación se saltan
    }
    return s;
}
const char* port_phrase(uint32_t id) {
    static std::map<uint32_t, std::string> text;   // el juego se queda con el puntero durante el frame
    std::lock_guard<std::recursive_mutex> l(g_in_mu);
    std::string s;
    if (id == g::txDriveB || id == g::txDriveC) id = g::txDrive;    // variantes por esquema táctil
    if (id >= kLabel && id < kLabel + kN) s = tr(kActions[id - kLabel].en, kActions[id - kLabel].es);
    else if ((id >= kKeyText && id < kKeyText + kN) || (id >= kPadText && id < kPadText + kN)) {
        const int dev = id >= kPadText, i = (int)(id - (dev ? kPadText : kKeyText));
        if (g_capture.dev == dev && g_capture.action == i) s = dev ? tr("Press a button...", "Pulsa un botón...") : tr("Press a key...", "Pulsa una tecla...");
        else for (auto& k : binds(!dev, kActions[i].name)) s += (s.empty() ? "" : ", ") + key_label(k);
        if (s.empty()) s = "-";
    } else if (id >= kTxStationEntry && id - kTxStationEntry < g_station_text.size()) {
        s = g_station_text[id - kTxStationEntry];
    } else if (id == kTxStationBlank) {
        s = " ";
    } else if (id >= kTxMusicSource && id <= kTxStationStatus) {
        static const char* const en[] = {"Radio source", "Game radio", "Local music", "Custom stations", "Music volume (%)", "Station status"};
        static const char* const es[] = {"Fuente de radio", "Radio del juego", "Música local", "Estaciones personalizadas", "Volumen de música (%)", "Estado de estaciones"};
        s = tr(en[id - kTxMusicSource], es[id - kTxMusicSource]);
    } else if (id >= kOwn) {
        s = id == kTxKeyboard ? tr("Keyboard & mouse", "Teclado y ratón") : id == kTxPad ? tr("Gamepad", "Mando")
             : id == kTxMouseSpeed ? tr("Mouse sensitivity", "Sensibilidad del ratón")
             : id == kTxScreen ? tr("Window mode", "Modo de ventana") : id == kTxWindowed ? tr("Windowed", "Ventana")
             : id == kTxFullscreen ? tr("Fullscreen", "Pantalla completa") : id == kTxBorderless ? tr("Borderless", "Sin bordes") :
             id == kTxHudSize ? tr("HUD size (%)", "Tamaño del HUD (%)") : id == kTxHelpSize ? tr("Help size (%)", "Tamaño de la ayuda (%)")
             : id == kTxMapSize ? tr("Minimap size (%)", "Tamaño del minimapa (%)") : id == kTxMinimal ? tr("Minimal HUD", "HUD mínimo")
             : id == kTxResetHud ? tr("Restore HUD", "Restablecer HUD") : tr("Restore controls", "Restablecer controles");
    } else {
        const char* t = nullptr;
        for (auto& p : kTouchPhrases) if (p.id == id) t = spanish() ? p.es : g_cfg.locale.compare(0, 2, "en") == 0 ? p.en : nullptr;
        if (!t) return nullptr;
        while (const char* a = std::strchr(t, '{')) {
            const char* b = std::strchr(a, '}');
            s.append(t, a), s += action_key(std::string(a + 1, b).c_str()), t = b + 1;
        }
        s += t;
    }
    std::string& out = text[id];
    s = latin1(s);
    if (out != s) out = s;
    return out.c_str();
}
bool phrase(rt::Ctx* c) {
    const uint32_t id = (uint32_t)c->x[0];
    static const uint32_t first = std::min_element(std::begin(kTouchPhrases), std::end(kTouchPhrases), [](auto& a, auto& b) { return a.id < b.id; })->id;
    if (id < first) return false;
    const char* s = port_phrase(id);
    if (s) c->x[0] = (uint64_t)s;
    return s;
}

struct Keep { rt::Ctx* c; rt::Ctx saved; explicit Keep(rt::Ctx* x) : c(x), saved(*x) {} ~Keep() { *c = saved; } };

// ---- tamaño del HUD, de la ayuda y del minimapa. El juego coloca y dibuja en "dp" de kUiScale y, en la misma función y con los
// mismos números, comprueba los toques; lo que miden los iconos y las letras está en unas tablas que él mismo reescala al cambiar la
// densidad. Dentro de un Scaled las dos cosas valen lo suyo por el factor; fuera, en los menús, lo de siempre.
float ui_scale() { return rd<float>(g::kUiScale); }
float g_factor = 1;   // el de ahora; todo esto es del hilo del juego
void set_factor(rt::Ctx* c, float f) {
    static const uint64_t n = (g::kGlyphs - g::kGlyphBase) / 24;   // iconos y letras: 2 tablas de 12 bytes cada uno y la que se usa, de 28
    static const struct { uint64_t at; size_t size; } parts[] = {
        {g::kGlyphBase, g::kGlyphs - g::kGlyphBase + 28 * n}, {g::kGlyphLine, 8}, {g::kGlyphDigits, 16}, {g::kGlyphScale, 4}, {g::kUiScale, 4}};
    static std::vector<uint8_t> base;   // lo de factor 1: multiplicar y dividir en cada frame iría sumando errores de redondeo
    if (f == g_factor) return;
    size_t i = 0;
    if (g_factor == 1) {
        base.clear();
        for (auto& p : parts) { auto* q = reinterpret_cast<const uint8_t*>(rt::g_base + p.at); base.insert(base.end(), q, q + p.size); }
    } else for (auto& p : parts) std::memcpy(reinterpret_cast<void*>(rt::g_base + p.at), base.data() + i, p.size), i += p.size;
    g_factor = f;
    if (f == 1) return;
    Keep k(c);
    const int32_t image = rd<int32_t>(g::kGlyphImage);   // fnGlyphScale la olvida; no depende del tamaño
    wr<float>(g::kUiScale, rd<float>(g::kUiScale) * f);
    rt::set_scalar<float>(c->vr[0], rd<float>(g::kGlyphScale) * f);
    rt::call(c, rt::g_base + g::fnGlyphScale);
    rt::call(c, rt::g_base + g::fnGlyphDigits);
    wr<int32_t>(g::kGlyphImage, image);
}
struct Scaled {
    rt::Ctx* c;
    float before = g_factor;
    Scaled(rt::Ctx* x, float f) : c(x) { set_factor(c, f); }
    ~Scaled() { set_factor(c, before); }
};
float factor(int Config::* pct) { std::lock_guard<std::recursive_mutex> l(g_in_mu); return (float)(g_cfg.*pct) / 100; }
bool minimal_hud() { std::lock_guard<std::recursive_mutex> l(g_in_mu); return g_cfg.minimal_hud; }
// Enganche en la entrada de una función del juego: la llama entera con otro tamaño. La segunda vez que pasa por aquí es esa llamada.
bool scaled_call(rt::Ctx* c, uint64_t fn, float f) {
    static std::set<uint64_t> inside;
    if (!inside.insert(fn).second) return false;
    { Scaled s(c, f); rt::call(c, rt::g_base + fn); }
    inside.erase(fn);
    return true;
}
// El minimapa crece desde la izquierda y el resto desde la derecha. Si lo pedido no cabe a lo ancho, se reducen los dos lo mismo.
constexpr float kMapWidth = 160;   // pausa y minimapa en dp, medido en pantalla
struct Sizes { float hud, map; };
Sizes fit_sizes(Sizes want, float screen, float hud) {   // anchos en dp a tamaño 1: pantalla y bloque más ancho de la derecha
    const float k = std::min(1.0f, screen / (kMapWidth * want.map + hud * want.hud));
    return {want.hud * k, want.map * k};
}
Sizes g_now{1, 1};
// Anchos en dp de lo que se dibujó en el frame anterior; 0 si no lo había.
float g_vehicle_width = 0;   // bloque del vehículo
float g_panel_width = 0;     // panel de un evento o de una tienda
bool g_in_hud = false;       // dibujando el HUD de la partida: el minimapa de los mapas de los menús no cambia
bool hud_a(rt::Ctx* c) {
    if (g_in_hud) return false;
    float weapons = 0;
    for (int i = 0; i < 12; i++) weapons += (int32_t)ask(c, g::fnAmmo, rd<uint32_t>(g::kPlayer), (uint64_t)i) > 0 ? 44 : 0;   // la tira de armas: 44 dp cada una, medido
    g_now = fit_sizes({factor(&Config::hud_scale), factor(&Config::minimap_scale)}, (float)device().width / ui_scale(), std::max({weapons, g_vehicle_width, g_panel_width}));
    g_vehicle_width = g_panel_width = 0;
    g_in_hud = true;
    scaled_call(c, g::fnHudA, g_now.hud);
    g_in_hud = false;
    return true;
}
bool hud_b(rt::Ctx* c) { return scaled_call(c, g::fnHudB, g_now.hud); }
bool minimap(rt::Ctx* c) {
    if (!g_in_hud) return false;
    for (int i = 0; i < 2; i++) rt::set_scalar<float>(c->vr[i], rt::lane<float>(c->vr[i], 0) * g_now.map / g_factor);   // el margen hasta la esquina
    if (!scaled_call(c, g::fnMinimap, g_now.map)) return false;
    // Antes de mirar el círculo, el juego exige que el toque caiga en un rectángulo que solo calcula al arrancar.
    const float reach = rd<float>(g::kMapRadius) + 6 * ui_scale() * g_now.map / g_factor;
    for (uint64_t i = 0; i < 2; i++) wr<int32_t>(g::kMapZone + 4 * i, (int32_t)(rd<float>(g::kMapCenter + 4 * i) + reach));
    std::lock_guard<std::recursive_mutex> l(g_in_mu);
    if (g_playing) g_seen["minimapa"] = {rd<float>(g::kMapCenter) - reach, rd<float>(g::kMapCenter + 4) - reach, 2 * reach, 2 * reach};
    return true;
}
bool minimap_hit(rt::Ctx* c) {
    if (!scaled_call(c, g::fnMinimapHit, g_now.map)) return false;
    if (c->x[0] == 1 && minimal_hud()) c->x[0] = 0;   // 1: en el botón de pausa, que no se ve
    return true;
}
bool pause_button(rt::Ctx* c) { if (g_in_hud && minimal_hud()) c->x[1] = 0; return false; }

// HUD mínimo: el bloque del vehículo se queda sin la fila de botones. El juego la recorre igual, para que respondan las teclas.
bool g_hidden_row = false;
bool vehicle(rt::Ctx* c) {
    static bool inside = false;
    if (inside || !minimal_hud()) return false;
    inside = g_hidden_row = true;
    rt::call(c, rt::g_base + g::fnVehicle);
    inside = g_hidden_row = false;
    return true;
}
bool row_width(rt::Ctx* c) {
    if (g_hidden_row) c->x[24] = c->x[10] = 0;
    g_vehicle_width = (float)(int32_t)(c->x[24] + c->x[28] + c->x[10]) + 83;   // x28, el nombre; 83: márgenes, revoluciones y velocidad
    return false;
}
// El juego esconde los iconos que caen sobre los controles táctiles, que aquí no se ven y crecen con el HUD. Sin icono no hay tecla.
bool touch_limit(rt::Ctx* c) { rt::set_scalar<float>(c->vr[0], 1e9f); return false; }
bool row_begin(rt::Ctx* c) { if (g_hidden_row) c->x[22] = 0; return false; }

// ---- dibujo con las funciones del juego, desde dentro de las suyas
void floats(rt::Ctx* c, std::initializer_list<float> v) { int i = 0; for (float f : v) rt::set_scalar<float>(c->vr[i++], f); }
void draw_box(rt::Ctx* c, float x0, float y0, float x1, float y1, uint32_t left, uint32_t right) {   // colores AABBGGRR
    Keep k(c);
    floats(c, {x0, y0, x1, y1});
    rt::call(c, rt::g_base + g::fnBox, g::kBoxStyle, left, right, left, right);
}
float text_width(rt::Ctx* c, const char* s) {
    Keep k(c);
    const std::string t = latin1(s);
    rt::call(c, rt::g_base + g::fnTextWidth, 0, (uint64_t)t.c_str(), 0);
    return rt::lane<float>(c->vr[0], 0);
}
void draw_text(rt::Ctx* c, float x, float y, const char* s, uint32_t color, int align) {   // align: 0 izquierda, 1 centro, 2 derecha
    Keep k(c);
    floats(c, {x, y});
    const std::string t = latin1(s);
    rt::call(c, rt::g_base + g::fnText, 0, (uint64_t)t.c_str(), color, (uint64_t)align);
}
// La tecla de una acción (o label), centrada en cx.
void draw_key(rt::Ctx* c, float cx, float y, const char* action, const char* label = nullptr) {
    std::string s = label ? label : "";
    if (!label) { std::lock_guard<std::recursive_mutex> l(g_in_mu); s = action_key(action); }
    const float full = text_width(c, s.c_str()) + 6 * ui_scale(), room = 38 * ui_scale();   // los botones van cada 39 dp
    const Scaled fitted(c, g_factor * std::min(1.0f, room / full));
    const float u = ui_scale(), w = std::max(std::min(full, room), 15 * u);
    draw_box(c, cx - w / 2, y, cx + w / 2, y + 16 * u, 0xe0ffffff, 0xe0ffffff);
    draw_text(c, cx, y, s.c_str(), 0xff101010, 1);
}

using HelpLines = std::vector<std::pair<std::string, std::string>>;

void draw_help_lines(rt::Ctx* c, const HelpLines& lines, float fade, bool photo = false) {
    const Scaled scaled(c, factor(&Config::help_scale));
    const float n_rows = (float)lines.size();
    const uint32_t alpha = (uint32_t)(fade * 255) << 24;
    const auto [width, height] = photo ? photo_extent() : std::pair((float)device().width, (float)device().height);
    float name = 0, key = 0, u = ui_scale();
    for (auto& [n, k] : lines) name = std::max(name, text_width(c, n.c_str())), key = std::max(key, text_width(c, k.c_str()));
    // En partida, queda a la derecha del minimapa y debajo de las armas y los botones del vehículo.
    const float dp = u / g_factor, free_w = width - (photo ? 0 : kMapWidth * dp * g_now.map);
    const float free_h = height - (photo ? 0 : 110 * dp * g_now.hud);
    const float fit = std::min({1.0f, free_w / (name + key + 54 * u), free_h / (15 * u * n_rows + 34 * u)});
    const Scaled fitted(c, g_factor * fit);
    u *= fit;
    const float row = 15 * u, w = (name + key) * fit + 30 * u, x1 = photo || g_preview ? 12 * u + w : width - 12 * u;
    const float x0 = x1 - w, y1 = height - 12 * u, y0 = y1 - row * n_rows - 10 * u;
    draw_box(c, x0, y0, x1, y1, (uint32_t)(fade * 160) << 24, (uint32_t)(fade * 160) << 24);
    float y = y0 + 4 * u;
    for (auto& [n, k] : lines) {
        draw_text(c, x0 + 8 * u, y, n.c_str(), alpha | 0xffffff, 0);
        draw_text(c, x1 - 8 * u, y, k.c_str(), alpha | 0x40cfff, 2);
        y += row;
    }
}

// ---- panel de controles: la primera vez que se entra en cada modo, y con la acción "ayuda"
void draw_help(rt::Ctx* c) {
    constexpr int F = 1 << FOOT, S = 1 << STICK, A = 1 << FLY, D = 1 << DRIVE, P = 1 << (DRIVE + 1), ALL = F | S | A | D | P;   // P: pasajero
    static const struct { int modes; const char *en, *es; std::vector<const char*> keys; } rows[] = {
        {F | S, "Move", "Moverse", {"adelante", "izquierda", "atras", "derecha"}},
        {D, "Drive", "Conducir", {"adelante", "izquierda", "atras", "derecha"}},
        {A, "Fly", "Volar", {"adelante", "izquierda", "atras", "derecha"}},
        {A, "Up / down", "Subir / bajar", {"saltar", "bajar"}},
        {ALL, "Look and aim", "Mirar y apuntar", {}},
        {ALL, "Change viewpoint", "Cambiar perspectiva", {"perspectiva"}},
        {ALL, "Shoot", "Disparar", {"disparar"}},
        {ALL, "Aim", "Apuntar", {"apuntar"}},
        {ALL, "Change weapon", "Cambiar de arma", {"arma"}},
        {F, "Jump", "Saltar", {"saltar"}},
        {F, "Get in a vehicle", "Subir a un vehículo", {"entrar"}},
        {S | A | D | P, "Get out", "Bajar", {"entrar"}},
        {P, "Change seat", "Cambiar de asiento", {"asiento"}},
        {F, "Interact", "Interactuar", {"interactuar"}},
        {D, "Horn", "Claxon", {"claxon"}},
        {ALL, "Map", "Mapa", {"mapa"}},
        {ALL, "Map only (in pause)", "Solo mapa (en la pausa)", {"solo_mapa"}},
        {ALL, "Pause", "Pausa", {"pausa"}},
        {ALL, "This help", "Esta ayuda", {"ayuda"}},
    };
    static Uint64 shown = 0;
    static int seen = 0;
    const Mode mode = game_mode();
    const int m = mode == FOOT && rt::ld<uint64_t>(player_object() + g::oVehicle) ? DRIVE + 1 : mode;
    const Uint64 now = SDL_GetTicks();
    Uint64 until;
    HelpLines lines;
    {
        std::lock_guard<std::recursive_mutex> l(g_in_mu);
        if (g_preview) until = rd<int32_t>(g::kMenuItem) == kRowHelpSize ? now + 1000 : 0;   // el deslizador de su tamaño
        else {
            if (pressed("ayuda")) shown = shown > now ? 0 : now + 15000;
            if (m != NONE && !(seen >> m & 1)) seen |= 1 << m, shown = now + 10000;
            until = shown;
        }
        if (m == NONE || now >= until) return;
        if ((S | A | D | P) >> m & 1) {
            const auto key = action_key("radio");
            if (key != "-") {
                if (g_cfg.radio.source == radio::Source::local) {
                    lines.emplace_back(tr("Next song", "Canción siguiente"), key);
                    lines.emplace_back(tr("Previous song", "Canción anterior"), key + " (0.35-1.1 s)");
                    lines.emplace_back(tr("Local music on / off", "Encender o apagar música local"), key + " (1.1 s+)");
                } else lines.emplace_back(tr("Next station", "Otra emisora"), key);
            }
        }
        for (auto& r : rows) {
            if (!(r.modes >> m & 1)) continue;
            std::string k;
            for (auto* a : r.keys) k += (k.empty() ? "" : " ") + action_key(a);
            if (r.keys.empty()) k = g_pad_last ? "RS" : tr("Mouse", "Ratón");
            else if (r.keys.size() == 4 && g_pad_last) k = "LS";
            if (k != "-") lines.emplace_back(tr(r.en, r.es), k);
        }
    }
    draw_help_lines(c, lines, std::min(1.0f, (float)(until - now) / 500));
}

void draw_radio(rt::Ctx* c) {
    static std::string first, second;
    static Uint64 until = 0;
    if (g_preview) return;
    if (g_cfg.radio.source == radio::Source::game || !radio::vehicle_radio_active()) {
        first.clear();
        second.clear();
        return;
    }
    const auto state = radio::display();
    const auto now = SDL_GetTicks();
    std::string a = state.station, b = state.track;
    if (state.indexing) a = tr("Scanning music...", "Buscando canciones...");
    else if (state.empty) a = tr("No playable tracks or stations", "Sin canciones o estaciones válidas");
    else if (state.off) a = tr("Radio off", "Radio apagada");
    if (a != first || b != second) first = std::move(a), second = std::move(b), until = now + 5000;
    if (now >= until || (first.empty() && second.empty())) return;

    auto text = [](const std::string& name) {
        std::string s = name;
        if (s.size() > 100) {
            size_t end = 97;
            while ((static_cast<unsigned char>(s[end]) & 0xc0) == 0x80) --end;
            s.replace(end, std::string::npos, "...");
        }
        for (auto& c : s) if (static_cast<unsigned char>(c) < 32) c = ' ';
        return s;
    };
    const auto title = text(first), track = text(second);
    const Scaled scaled(c, factor(&Config::help_scale));
    const float center = device().width / 2.0f, width = std::max(text_width(c, title.c_str()), text_width(c, track.c_str()));
    const float fit = std::min(1.0f, center * 1.25f / (width + 20 * ui_scale()));
    const Scaled fitted(c, g_factor * fit);
    const float u = ui_scale(), w = width * fit + 20 * u;
    const int rows = int(!title.empty()) + int(!track.empty());
    draw_box(c, center - w / 2, 10 * u, center + w / 2, (18 + rows * 14) * u, 0xb0000000, 0xb0000000);
    if (!title.empty()) draw_text(c, center, 14 * u, title.c_str(), 0xffffffff, 1);
    if (!track.empty()) draw_text(c, center, (title.empty() ? 14 : 28) * u, track.c_str(), 0xffffffff, 1);
}

// ---- Opciones > Controles, Gráficos y Audio
struct MenuRow { int32_t type, phrase; uint64_t a, b; };
constexpr uint64_t kSizeSlider = 5 | kMaxScale / 5 << 8 | kMinScale / 5 << 16 | 70 / 5 << 24;   // en pasos de 5
MenuRow g_controls[] = {{0, g::txControls, 0, 0}, {2, kTxKeyboard, 0, 0}, {2, kTxPad, 0, 0},
                        {0x27, kTxMouseSpeed, 0x0a011e01, 0},   // deslizador: bytes inicial, mínimo, máximo, paso
                        {0x23, g::txInvertY, 0, 0}, {0x27, kTxHudSize, kSizeSlider, 0}, {0x27, kTxHelpSize, kSizeSlider, 0},
                        {0x27, kTxMapSize, kSizeSlider, 0}, {0x23, kTxMinimal, 0, 0}, {2, kTxResetHud, 0, 0}, {2, kTxReset, 0, 0}, {1, 0, 0, 0}};
MenuRow g_pages[2][kN + 2];
int32_t g_page_values[2][kN][2], g_first = 0, g_speed = 10, g_invert = 0, g_sizes[3], g_minimal = 0;
constexpr int Config::* kSizes[3] = {&Config::hud_scale, &Config::help_scale, &Config::minimap_scale};   // en el orden del menú
bool g_from_pause = false;                          // se ha llegado a Controles desde la pausa, no desde el menú principal
constexpr uint64_t kGraphics[2] = {g::kGraphicsMain, g::kGraphicsPause};
std::vector<MenuRow> g_graphics[2];                  // las del juego, con el modo de ventana en primer lugar
constexpr uint64_t kAudioMenus[] = {g::kAudioMain, g::kAudioPause};
std::vector<MenuRow> g_audio_menu[2], g_station_menu[2];
int32_t g_source_names[] = {kTxGameRadio, kTxLocalMusic, kTxStations, -1}, g_source = 0, g_music_volume = 100;
int32_t g_station_dummy = 0, g_station_values[] = {kTxStationBlank, -1};
int32_t g_screen_names[] = {(int32_t)kTxWindowed, (int32_t)kTxFullscreen, (int32_t)kTxBorderless, -1}, g_screen = 0;
void install_menu() {
    auto p = [](auto* x) { return (uint64_t)x; };
    for (int v = 0; v < 2; v++) {
        auto* row = reinterpret_cast<const MenuRow*>(rt::g_base + kGraphics[v]);
        int n = 0;
        while (row[n].type != 1) n++;
        g_graphics[v].assign(row, row + n + 1);
        g_graphics[v].insert(g_graphics[v].begin() + 1, MenuRow{0x23, (int32_t)kTxScreen, p(g_screen_names), p(&g_screen)});

        row = reinterpret_cast<const MenuRow*>(rt::g_base + kAudioMenus[v]);
        n = 0;
        while (row[n].type != 1) n++;
        g_audio_menu[v].assign(row, row + n + 1);
        const auto mode = std::ranges::find_if(g_audio_menu[v], [](const MenuRow& r) { return r.b == rt::g_base + g::kMusicMode; });
        if (mode == g_audio_menu[v].end()) continue;
        auto& stations = g_station_menu[v];
        stations.push_back({0, kTxStationStatus, 0, 0});
        for (size_t i = 0; i < std::max<size_t>(1, g_cfg.radio.station_folders.size()); ++i)
            stations.push_back({0x23, static_cast<int32_t>(kTxStationEntry + i), p(g_station_values), p(&g_station_dummy)});
        stations.push_back({1, 0, 0, 0});
        constexpr uint64_t volume_slider = 1 | 100 << 8 | 100 << 24;
        g_audio_menu[v].insert(mode + 1, {{0x23, kTxMusicSource, p(g_source_names), p(&g_source)},
            {0x27, kTxMusicVolume, volume_slider, p(&g_music_volume)},
            {2, kTxStationStatus, p(stations.data()), 0}});
        stations.back().a = p(g_audio_menu[v].data());
    }
    g_screen = g_cfg.screen;
    g_source = int(g_cfg.radio.source), g_music_volume = g_cfg.radio.volume;
    for (int d = 0; d < 2; d++) {
        g_pages[d][0] = {0, (int32_t)(d ? kTxPad : kTxKeyboard), 0, 0};
        for (int i = 0; i < kN; i++) {
            g_page_values[d][i][0] = (int32_t)(d ? kPadText : kKeyText) + i, g_page_values[d][i][1] = -1;
            g_pages[d][i + 1] = {0x23, (int32_t)kLabel + i, p(g_page_values[d][i]), p(&g_first)};
        }
        g_pages[d][kN + 1] = {1, 0, p(g_controls), 0};
        g_controls[1 + d].a = p(g_pages[d]);
    }
    g_controls[kRowSpeed].b = p(&g_speed);
    g_controls[kRowInvert].a = g_controls[kRowMinimal].a = rt::g_base + g::kNoYes;
    g_controls[kRowInvert].b = p(&g_invert), g_controls[kRowMinimal].b = p(&g_minimal);
    for (int i = 0; i < 3; i++) g_controls[kRowHudSize + i].b = p(&g_sizes[i]), g_sizes[i] = g_cfg.*kSizes[i];
    g_minimal = g_cfg.minimal_hud;
    g_controls[kRowResetHud].a = g_controls[kRowReset].a = p(g_controls);
    g_speed = std::clamp((int)std::lround(g_cfg.mouse_speed * 10), 1, 30), g_invert = g_cfg.mouse_invert;
}
// Cambia las opciones "Controles" y "Gráficos" del menú abierto (hay varias tablas: principal, pausa, ayuda...) por las del port.
void link_menus(uint64_t table) {
    bool pause = false, controls = false;
    for (int i = 0; i < 64; i++, table += sizeof(MenuRow)) {
        const int32_t type = rt::ld<int32_t>(table);
        if (type == 1) break;
        if (type != 2) continue;
        for (int v = 0; v < 2; v++) {
            const auto child = rt::ld<uint64_t>(table + 8);
            if (child == rt::g_base + kGraphics[v]) rt::st<uint64_t>(table + 8, (uint64_t)g_graphics[v].data());
            if (child == rt::g_base + kAudioMenus[v]) rt::st<uint64_t>(table + 8, (uint64_t)g_audio_menu[v].data());
        }
        pause |= rt::ld<uint64_t>(table + 8) == (uint64_t)g_graphics[1].data();
        if (rt::ld<int32_t>(table + 4) != (int32_t)g::txControls) continue;
        rt::st<uint64_t>(table + 8, (uint64_t)g_controls);
        g_controls[kRowEnd].a = table - (uint64_t)i * sizeof(MenuRow);   // a dónde se vuelve
        controls = true;
    }
    if (controls) g_from_pause = pause;
}
// FUN_00427b34(tabla): ¿es Gráficos en la pausa? El juego deja entonces ver la partida detrás. En Controles también, para ver los tamaños.
bool menu_graphics(rt::Ctx* c) {
    if (c->x[0] != (uint64_t)g_graphics[1].data() && !(g_from_pause && c->x[0] == (uint64_t)g_controls)) return false;
    c->x[0] = 1;
    return true;
}
// ---- solo mapa: en la pausa, el mapa sin el menú, los iconos, la hora ni los paneles
size_t g_map_seen = (size_t)-8;   // último frame con el mapa de la pausa dibujado (map_icons)
bool map_icons(rt::Ctx*) { g_map_seen = vk_frames(); return g_map; }   // true: sin iconos, hora ni contador
bool map_icon_tap(rt::Ctx*) { return g_map; }                         // true: el toque en un icono no lo abre
void set_map(bool on) {   // los paneles abiertos se ocultan y vuelven tal cual
    // kRunning: un panel abierto lo deja a 0 y entonces el mapa no atiende los dedos; solo el cierre del juego lo vuelve a 1
    static const uint64_t hide[] = {g::kListOpen, g::kChatOpen, g::kCoinShop, g::kPausePopup, g::kRunning};
    static uint8_t saved[std::size(hide)];
    for (size_t i = 0; i < std::size(hide); i++) {
        if (on) saved[i] = rd<uint8_t>(hide[i]), wr<uint8_t>(hide[i], hide[i] == g::kRunning);
        else wr<uint8_t>(hide[i], saved[i]);
    }
    g_map = on;
    log(on ? "mapa: solo mapa" : "mapa: vuelta a la pausa");
}
// Teclas y sticks mueven el centro (en pantalla, 0,9 altos por segundo, sea cual sea el zoom); los gatillos y el stick derecho
// piden zoom, que hace pinch_tick con dos dedos.
void map_move() {
    static Uint64 last = 0;
    const Uint64 now = SDL_GetTicksNS();
    const float dt = last && now - last < 100000000 ? (float)(now - last) / 1e9f : 0;
    last = now;
    float dx, dy;
    {
        std::lock_guard<std::recursive_mutex> l(g_in_mu);
        auto keys = [](const char* a) {   // solo el teclado: el stick derecho es el zoom
            float v = 0;
            for (auto& k : binds(true, a)) if (auto it = g_src.find("K:" + k); it != g_src.end()) v = std::max(v, it->second);
            return v;
        };
        auto axis = [](const char* n) { auto it = g_src.find(n); return it == g_src.end() ? 0.0f : it->second; };
        dx = std::clamp(value("derecha") - value("izquierda") + keys("camara_derecha") - keys("camara_izquierda"), -1.0f, 1.0f);
        dy = std::clamp(value("atras") - value("adelante") + keys("camara_abajo") - keys("camara_arriba"), -1.0f, 1.0f);
        const float rs = -axis("righty"), z = axis("righttrigger") - axis("lefttrigger") + (std::fabs(rs) > 0.2f ? rs : 0);
        if (z) g_map_zoom += z * 1.5f * dt, g_map_anchor = {-1, -1};
    }
    if (!dx && !dy) return;
    const float lim = std::bit_cast<float>((uint32_t)g::kMapLimit), v = 0.9f * (float)device().height * dt / std::max(rd<float>(g::kMapZoom), 0.001f);
    wr<float>(g::kMapX, std::clamp(rd<float>(g::kMapX) + dx * v, -lim, lim));
    wr<float>(g::kMapY, std::clamp(rd<float>(g::kMapY) + dy * v, -lim, lim));
}
// En la pausa, el alfa de fnBox se queda en mucho menos: 0xf0 sale como un negro a media transparencia.
void draw_map_button(rt::Ctx* c) {   // abajo a la derecha, con su tecla; con la escala del HUD
    const Scaled scaled(c, factor(&Config::hud_scale));
    const float u = ui_scale(), x1 = (float)device().width - 12 * u, y1 = (float)device().height - 12 * u;
    const char* t = tr("MAP", "MAPA");
    const float x0 = x1 - text_width(c, t) - 58 * u, y0 = y1 - 24 * u;
    draw_box(c, x0, y0, x1, y1, 0xf0000000, 0xf0000000);
    draw_key(c, x0 + 23 * u, y0 + 4 * u, "solo_mapa");
    draw_text(c, x1 - 8 * u, y0 + 4 * u, t, 0xffffffff, 2);
    std::lock_guard<std::recursive_mutex> l(g_in_mu);
    const SDL_FRect r{x0, y0, x1 - x0, y1 - y0};
    if (r.x != g_map_button.x || r.w != g_map_button.w)   // para las pruebas (mapa.sh): dónde pulsar a cada escala
        log("mapa: botón en " + std::to_string((int)r.x) + "," + std::to_string((int)r.y) + " " + std::to_string((int)r.w) + "x" + std::to_string((int)r.h));
    g_map_button = r, g_map_button_frame = vk_frames();
}
void draw_map_line(rt::Ctx* c) {   // los controles del modo, abajo; con la escala de la ayuda
    std::string s;
    {
        std::lock_guard<std::recursive_mutex> l(g_in_mu);
        const std::string back = action_key("solo_mapa");
        s = g_pad_last ? tr("LS: move   LT RT, RS: zoom   A: tap (hold: pin)   B, ", "LS: mover   LT RT, RS: zoom   A: tocar (mantener: marcar)   B, ") + back + tr(": back", ": volver")
                       : tr("Drag, WASD, arrows: move   Ctrl + wheel, + -: zoom   Click: choose   Hold: pin   Esc, ",
                            "Arrastrar, WASD, flechas: mover   Ctrl + rueda, + -: zoom   Clic: elegir   Mantener: marcar   Esc, ") + back + tr(": back", ": volver");
    }
    const Scaled scaled(c, factor(&Config::help_scale));
    const float W = (float)device().width, H = (float)device().height;
    const Scaled fitted(c, g_factor * std::min(1.0f, (W - 24 * ui_scale()) / (text_width(c, s.c_str()) + 16 * ui_scale())));
    const float u = ui_scale(), w = text_width(c, s.c_str()) + 16 * u, y1 = H - 8 * u, y0 = y1 - 20 * u;
    draw_box(c, (W - w) / 2, y0, (W + w) / 2, y1, 0xf0000000, 0xf0000000);
    draw_text(c, W / 2, y0 + 3 * u, s.c_str(), 0xffffffff, 1);
}
// Vista previa: en las opciones del HUD de Controles, abierto desde la pausa, el HUD se dibuja detrás del menú, parado y sin atender clics ni teclas.
bool menu_draw(rt::Ctx* c) {
    if (g_close_panel.exchange(false)) ask(c, g::fnClosePanels, 1);   // Escape con un panel de la pausa (pause_panel)
    const bool map = vk_frames() - g_map_seen < 3;   // se ve el mapa de la pausa
    if (g_map_req.exchange(false) && (map || g_map)) set_map(!g_map);
    if (g_map && !map) set_map(false);
    if (g_map || map) {   // en plano: aquí el menú de la pausa dibuja inclinado
        Keep k(c);
        const uint64_t flat = rd<int32_t>(g::kFlat);
        rt::call(c, rt::g_base + g::fnFlat, 1);
        if (g_map) map_move(), draw_map_line(c);
        else draw_map_button(c);
        rt::call(c, rt::g_base + g::fnFlat, flat);
    }
    if (g_map) { c->x[0] = 0; return true; }   // ni se dibuja el menú ni atiende nada: MENU_Update no se llama y "no ha elegido nada"
    const int sel = rd<int32_t>(g::kMenuItem);
    if (!g_from_pause || rd<uint64_t>(g::kMenuTable) != (uint64_t)g_controls || sel < kRowHudSize || sel > kRowResetHud) return false;
    Keep k(c);
    const uint64_t still[] = {g::kTicks, g::kHudAway, g::kPaused};   // sin avanzar, y sin apartar el HUD como hace la pausa
    int32_t was[3];
    const uint64_t flat = rd<int32_t>(g::kFlat);
    for (int i = 0; i < 3; i++) was[i] = rd<int32_t>(still[i]), wr<int32_t>(still[i], 0);
    rt::call(c, rt::g_base + g::fnFlat, 1);
    g_preview = true;
    rt::call(c, rt::g_base + g::fnHudA);
    rt::call(c, rt::g_base + g::fnHudB, 1, 0);
    g_preview = false;
    rt::call(c, rt::g_base + g::fnFlat, flat);
    for (int i = 0; i < 3; i++) wr<int32_t>(still[i], was[i]);
    return false;
}
// La tecla nueva sustituye a las que hubiera y se quita de las acciones con las que coincidiría.
void bind_key(Config& cfg, int dev, int action, const std::string& name) {
    auto& m = dev ? cfg.pad : cfg.keys;
    for (int j = 0; j < kN; j++)
        if (j != action && (kActions[j].when & kActions[action].when)) std::erase(m[kActions[j].name], name);
    m[kActions[action].name] = name.empty() ? std::vector<std::string>{} : std::vector<std::string>{name};
}
bool capture_event(const Ev& e) {   // con g_in_mu. true: el evento era para la captura
    if (g_capture.dev < 0) return false;
    std::string name;
    if (e.type == Ev::KEY && e.down) {
        if (e.name == "Escape") { g_capture.dev = -1; return true; }
        if (g_capture.dev == 0) name = e.name;
        if (e.name == "Delete" && std::strcmp(kActions[g_capture.action].name, "pausa")) {
            bind_key(g_cfg, g_capture.dev, g_capture.action, ""), g_capture.dev = -1, g_dirty = true;
            return true;
        }
    } else if (g_capture.dev == 1 && e.type == Ev::PAD && e.down) name = e.name;
    else if (g_capture.dev == 1 && e.type == Ev::AXIS && std::fabs(e.x) > 0.6f)
        name = e.name.find("trigger") != std::string::npos ? e.name : e.name + (e.x > 0 ? "+" : "-");
    if (name.empty()) return e.down != 0;   // las sueltas pasan, para no dejar nada pulsado
    bind_key(g_cfg, g_capture.dev, g_capture.action, name);
    g_capture.dev = -1, g_dirty = true;
    return true;
}
// juego.calidad de port.toml: los mismos valores que escribe el menú Gráficos.
void apply_quality(const std::string& q) {
    if (q == "menu") return;
    wr<int32_t>(g::kGfxAuto, q == "auto");   // Automatic
    if (q == "auto") return;
    const bool hi = q == "alta";
    const struct { uint64_t at; int32_t high, low; } v[] = {
        {g::kGfxScreen, 0, 1},   // resolución de pantalla: nativa, limitada
        {g::kGfxShadows, 2, 0},   // sombras
        {g::kGfxReflect, 0, 2},   // reflejos: altos, bajos
        {g::kGfxLamps, 0, 1},   // brillo de las farolas: alto, bajo
        {g::kGfxFog, 1, 0},   // niebla volumétrica
        {g::kGfxPath, 0, 1},   // path tracing: 0 = sí, 1 = no
        {g::kGfxHdr, 1, 0}};  // HDR
    for (auto& x : v) wr<int32_t>(x.at, hi ? x.high : x.low);
}
struct { int lo = 1 << 30, hi = -1; } g_rows;       // opciones dibujadas en este frame
void scroll_menu(float px) { wr<int32_t>(g::kMenuScroll, rd<int32_t>(g::kMenuScroll) + (int32_t)(px * 256)); }
// Una vez por frame con un menú abierto. accept: se ha elegido la opción; devuelve true si ya está atendida.
bool menu_tick(bool accept) {   // con g_in_mu
    static bool installed = false;
    if (!installed) installed = true, install_menu(), apply_quality(g_cfg.quality);
    g_first = 0;
    const int sel = rd<int32_t>(g::kMenuItem);
    if (int w = g_wheel.exchange(0)) scroll_menu((float)w * 80 * ui_scale());
    else if (!g_hover.active && g_rows.hi >= 0 && (sel < g_rows.lo || sel > g_rows.hi)) scroll_menu((sel > g_rows.hi ? -30.0f : 30.0f) * ui_scale());
    g_rows = {};
    static int speed = g_speed;   // el deslizador solo pisa la sensibilidad de port.toml cuando se mueve
    if (g_speed != speed) speed = g_speed, g_cfg.mouse_speed = (float)g_speed / 10, g_dirty = true;
    if (g_invert != g_cfg.mouse_invert) g_cfg.mouse_invert = g_invert, g_dirty = true;
    for (int i = 0; i < 3; i++) {   // como la sensibilidad: lo que diga port.toml vale hasta que se mueva el deslizador
        static int size[3] = {g_sizes[0], g_sizes[1], g_sizes[2]};
        if (g_sizes[i] != size[i]) size[i] = g_cfg.*kSizes[i] = g_sizes[i], g_dirty = true;
    }
    if (g_minimal != g_cfg.minimal_hud) g_cfg.minimal_hud = g_minimal, g_dirty = true;
    if (g_screen != g_cfg.screen) g_cfg.screen = g_screen, g_screen_dirty = g_dirty = true;
    const uint64_t t = rd<uint64_t>(g::kMenuTable);
    if (t) link_menus(t);
    if (g_source != int(g_cfg.radio.source) || g_music_volume != g_cfg.radio.volume) {
        g_cfg.radio.source = static_cast<radio::Source>(g_source);
        g_cfg.radio.volume = g_music_volume;
        radio::select(g_cfg.radio.source, g_cfg.radio.volume);
        g_dirty = true;
    }
    if ((t == (uint64_t)g_station_menu[0].data() || t == (uint64_t)g_station_menu[1].data()) && t)
        g_station_text = radio::station_status(spanish());
    if (!accept) return false;
    if ((t == (uint64_t)g_station_menu[0].data() || t == (uint64_t)g_station_menu[1].data()) && sel > 0 &&
        size_t(sel) <= std::max<size_t>(1, g_cfg.radio.station_folders.size())) return true;
    for (int d = 0; d < 2; d++)
        if (t == (uint64_t)g_pages[d] && sel >= 1 && sel <= kN) { g_capture = {d, sel - 1}; return true; }
    if (t == (uint64_t)g_controls && sel == kRowResetHud) {
        const Config def;
        for (int i = 0; i < 3; i++) g_sizes[i] = def.*kSizes[i];
        g_minimal = def.minimal_hud;
        return true;
    }
    if (t == (uint64_t)g_controls && sel == kRowReset) {
        const Config def = parse_config("");
        g_cfg.keys = def.keys, g_cfg.pad = def.pad, g_cfg.mouse_speed = def.mouse_speed, g_cfg.mouse_invert = def.mouse_invert;
        g_speed = 10, g_invert = 0, g_dirty = true;
        return true;
    }
    return false;
}
// En el hilo principal: guarda los cambios en port.toml.
void save_options_menu() {
    if (!g_dirty.exchange(false)) return;
    std::vector<Option> o;
    {
        std::lock_guard<std::recursive_mutex> l(g_in_mu);
        char b[16];
        std::snprintf(b, sizeof b, "%.1f", g_cfg.mouse_speed);
        o.push_back({"raton", "sensibilidad", b});
        o.push_back({"radio", "fuente", std::string("\"") + radio::source_names[int(g_cfg.radio.source)] + "\""});
        o.push_back({"radio", "volumen", std::to_string(g_cfg.radio.volume)});
        o.push_back({"ventana", "modo", std::string("\"") + kScreenNames[g_cfg.screen] + "\""});
        static const char* const sizes[3] = {"hud_escala", "ayuda_escala", "minimapa_escala"};
        for (int i = 0; i < 3; i++) o.push_back({"interfaz", sizes[i], std::to_string(g_cfg.*kSizes[i])});
        o.push_back({"interfaz", "hud_minimo", g_cfg.minimal_hud ? "true" : "false"});
        o.push_back({"raton", "invertir_y", g_cfg.mouse_invert ? "true" : "false"});
        for (int d = 0; d < 2; d++)
            for (auto& a : kActions) o.push_back({d ? "mando" : "teclas", a.name, toml_list((d ? g_cfg.pad : g_cfg.keys)[a.name])});
    }
    if (std::string err = save_options(g_cfg.path, o); !err.empty()) log("port.toml: " + err);
}
