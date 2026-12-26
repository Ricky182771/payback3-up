#include "captura_teclas.hpp"

#include <QDialog>
#include <QDialogButtonBox>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QVBoxLayout>

#include <array>
#include <span>

namespace {
// Posiciones del teclado US. En Wayland/X11 Qt entrega el código XKB (evdev + 8).
constexpr std::array<const char *, 84> base{
    "", "Escape", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "=", "Backspace", "Tab",
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "[", "]", "Return", "Left Ctrl", "A", "S", "D",
    "F", "G", "H", "J", "K", "L", ";", "'", "`", "Left Shift", "\\", "Z", "X", "C", "V", "B", "N",
    "M", ",", ".", "/", "Right Shift", "Keypad *", "Left Alt", "Space", "CapsLock", "F1", "F2", "F3",
    "F4", "F5", "F6", "F7", "F8", "F9", "F10", "Numlock", "ScrollLock", "Keypad 7", "Keypad 8",
    "Keypad 9", "Keypad -", "Keypad 4", "Keypad 5", "Keypad 6", "Keypad +", "Keypad 1", "Keypad 2",
    "Keypad 3", "Keypad 0", "Keypad .",
};

struct Tecla { quint32 codigo; const char *nombre; };
constexpr Tecla evdev[] = {
    {86, "NonUSBackslash"}, {87, "F11"}, {88, "F12"}, {96, "Keypad Enter"}, {97, "Right Ctrl"},
    {98, "Keypad /"}, {99, "PrintScreen"}, {100, "Right Alt"}, {102, "Home"}, {103, "Up"},
    {104, "PageUp"}, {105, "Left"}, {106, "Right"}, {107, "End"}, {108, "Down"}, {109, "PageDown"},
    {110, "Insert"}, {111, "Delete"}, {113, "Mute"}, {114, "VolumeDown"}, {115, "VolumeUp"},
    {117, "Keypad ="}, {119, "Pause"}, {121, "Keypad ,"}, {125, "Left GUI"}, {126, "Right GUI"},
    {127, "Application"},
};
constexpr Tecla windows[] = {
    {0x56, "NonUSBackslash"}, {0x57, "F11"}, {0x58, "F12"}, {0x11c, "Keypad Enter"},
    {0x11d, "Right Ctrl"}, {0x135, "Keypad /"}, {0x137, "PrintScreen"}, {0x138, "Right Alt"},
    {0x147, "Home"}, {0x148, "Up"}, {0x149, "PageUp"}, {0x14b, "Left"}, {0x14d, "Right"},
    {0x14f, "End"}, {0x150, "Down"}, {0x151, "PageDown"}, {0x152, "Insert"}, {0x153, "Delete"},
    {0x15b, "Left GUI"}, {0x15c, "Right GUI"}, {0x15d, "Application"},
};

QString nombreTecla(const QKeyEvent &evento)
{
    const auto plataforma = QGuiApplication::platformName();
    auto codigo = evento.nativeScanCode();
    if (codigo && (plataforma == "xcb" || plataforma.startsWith("wayland") || plataforma == "windows")) {
        const bool win = plataforma == "windows";
        if (!win && codigo >= 8) codigo -= 8;
        if (win && evento.key() == Qt::Key_Pause) return "Pause";
        if (win && evento.key() == Qt::Key_NumLock) return "Numlock";
        if (codigo < base.size()) return QString::fromLatin1(base[codigo]);
        for (const auto &tecla : win ? std::span<const Tecla>(windows) : std::span<const Tecla>(evdev)) {
            if (tecla.codigo == codigo) return QString::fromLatin1(tecla.nombre);
        }
    }
    switch (evento.key()) {
    case Qt::Key_Return: return "Return";
    case Qt::Key_Enter: return "Keypad Enter";
    case Qt::Key_Escape: return "Escape";
    case Qt::Key_Backtab: return "Tab";
    case Qt::Key_Space: return "Space";
    case Qt::Key_Shift: return "Left Shift";
    case Qt::Key_Control: return "Left Ctrl";
    case Qt::Key_Alt: return "Left Alt";
    case Qt::Key_AltGr: return "Right Alt";
    case Qt::Key_Meta: return "Left GUI";
    case Qt::Key_PageUp: return "PageUp";
    case Qt::Key_PageDown: return "PageDown";
    case Qt::Key_NumLock: return "Numlock";
    case Qt::Key_Print: return "PrintScreen";
    case Qt::Key_Menu: return "Application";
    default: break;
    }
    auto nombre = QKeySequence(evento.key()).toString(QKeySequence::PortableText);
    if (evento.modifiers().testFlag(Qt::KeypadModifier) && nombre.size() == 1)
        nombre.prepend("Keypad ");
    return nombre;
}

class Captura : public QLabel {
public:
    Captura(QDialog &ventana, bool espanol, const QStringList &scancodes, const QStringList &raton)
        : QLabel(espanol ? "Pulsa una tecla o usa un botón o la rueda del ratón aquí."
                         : "Press a key or use a mouse button or the wheel here."),
          ventana(ventana), espanol(espanol), scancodes(scancodes), raton(raton)
    {
        setObjectName("capturaTecla");
        setFrameShape(QFrame::StyledPanel);
        setAlignment(Qt::AlignCenter);
        setWordWrap(true);
        setMinimumSize(350, 98);
        setFocusPolicy(Qt::StrongFocus);
    }
    QString nombre;

protected:
    bool event(QEvent *evento) override
    {
        if (evento->type() == QEvent::ShortcutOverride) {
            evento->accept();
            return true;
        }
        if (evento->type() == QEvent::KeyPress) {
            auto *tecla = static_cast<QKeyEvent *>(evento);
            if (!tecla->isAutoRepeat()) {
                const auto valor = nombreTecla(*tecla);
                if (!valor.isEmpty() && scancodes.contains(valor))
                    aceptar(valor);
                else
                    setText(espanol ? "Tecla no reconocida. Pulsa otra tecla." : "Key not recognized. Press another key.");
            }
            return true;
        }
        return QLabel::event(evento);
    }

    void mousePressEvent(QMouseEvent *evento) override
    {
        QString boton;
        switch (evento->button()) {
        case Qt::LeftButton: boton = "Mouse Left"; break;
        case Qt::RightButton: boton = "Mouse Right"; break;
        case Qt::MiddleButton: boton = "Mouse Middle"; break;
        case Qt::BackButton: boton = "Mouse X1"; break;
        case Qt::ForwardButton: boton = "Mouse X2"; break;
        default: break;
        }
        if (raton.contains(boton)) aceptar(boton);
    }

    void wheelEvent(QWheelEvent *evento) override
    {
        const int delta = evento->angleDelta().y();
        const QString entrada = delta > 0 ? "Wheel Up" : "Wheel Down";
        if (delta && raton.contains(entrada)) aceptar(entrada);
    }

private:
    void aceptar(const QString &valor)
    {
        nombre = valor;
        ventana.accept();
    }

    QDialog &ventana;
    bool espanol;
    const QStringList &scancodes;
    const QStringList &raton;
};
}

QString capturarTecla(QWidget *padre, bool espanol, const QStringList &scancodes, const QStringList &raton)
{
    QDialog dialogo(padre);
    dialogo.setWindowTitle(espanol ? "Asignar tecla" : "Assign a key");
    auto *area = new Captura(dialogo, espanol, scancodes, raton);
    auto *botones = new QDialogButtonBox;
    botones->addButton(espanol ? "Cancelar" : "Cancel", QDialogButtonBox::RejectRole);
    QObject::connect(botones, &QDialogButtonBox::rejected, &dialogo, &QDialog::reject);
    auto *contenido = new QVBoxLayout(&dialogo);
    contenido->addWidget(area);
    contenido->addWidget(botones);
    area->setFocus();
    return dialogo.exec() == QDialog::Accepted ? area->nombre : QString();
}
