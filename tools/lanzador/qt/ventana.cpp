#include "ventana.hpp"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QGroupBox>
#include <QJsonArray>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QStandardPaths>
#include <QtConcurrentRun>

#include <optional>
#include <utility>

namespace {
QLabel *etiqueta(const QString &texto = {})
{
    auto *label = new QLabel(texto);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

void destacar(QLabel *etiqueta, int incremento = 0)
{
    auto fuente = etiqueta->font();
    fuente.setBold(true);
    fuente.setPointSizeF(fuente.pointSizeF() + incremento);
    etiqueta->setFont(fuente);
}

QPalette paletaTema(bool oscura)
{
    QPalette paleta;
    const QColor texto(oscura ? "#f0f1f3" : "#20242b");
    const QColor boton(oscura ? "#363940" : "#eceef1");
    paleta.setColor(QPalette::Window, QColor(oscura ? "#24262b" : "#f6f7f9"));
    paleta.setColor(QPalette::WindowText, texto);
    paleta.setColor(QPalette::Base, QColor(oscura ? "#1c1e22" : "#ffffff"));
    paleta.setColor(QPalette::AlternateBase, QColor(oscura ? "#2b2e34" : "#f1f3f6"));
    paleta.setColor(QPalette::Text, texto);
    paleta.setColor(QPalette::Button, boton);
    paleta.setColor(QPalette::ButtonText, texto);
    paleta.setColor(QPalette::ToolTipBase, boton);
    paleta.setColor(QPalette::ToolTipText, texto);
    paleta.setColor(QPalette::Highlight, QColor("#245db1"));
    paleta.setColor(QPalette::HighlightedText, Qt::white);
    const QColor desactivado(oscura ? "#a4a8b0" : "#646a75");
    for (const auto rol : {QPalette::Text, QPalette::ButtonText, QPalette::WindowText})
        paleta.setColor(QPalette::Disabled, rol, desactivado);
    return paleta;
}

struct ColaRegistro {
    QString datos;
    bool truncado = false;
};

std::optional<ColaRegistro> leerRegistro(const QString &ruta)
{
    if (!QFileInfo(ruta).isFile())
        return std::nullopt;
    QFile fichero(ruta);
    if (!fichero.open(QIODevice::ReadOnly))
        return std::nullopt;

    constexpr qint64 maxBytes = 64 * 1024;
    const auto inicio = qMax(qint64(0), fichero.size() - maxBytes);
    if (!fichero.seek(inicio))
        return std::nullopt;

    auto datos = fichero.read(maxBytes);
    if (fichero.error() != QFile::NoError)
        return std::nullopt;
    return ColaRegistro{QString::fromUtf8(datos).replace(QChar(0), QChar::ReplacementCharacter), inicio != 0};
}
}

Ventana::Ventana(ComandoMotor comando, const QString &ruta, bool espanol)
    : motor(std::move(comando)), espanol(espanol), paletaSistema(QApplication::palette())
{
    setWindowTitle("Payback 3 UP");
    resize(680, 600);
    setMinimumSize(420, 390);
    const auto documentos = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    ultimaCarpeta = documentos.isEmpty() ? QDir::homePath() : documentos;
    if (!ruta.isEmpty())
        rutaNueva = QDir::current().absoluteFilePath(ruta);

    auto *marca = etiqueta(windowTitle());
    destacar(marca, 8);
    version = etiqueta();
    auto *tema = new QComboBox;
    tema->setObjectName("tema");
    tema->addItems({texto("Sistema", "System"), texto("Claro", "Light"), texto("Oscuro", "Dark")});
    auto *etiquetaTema = etiqueta(texto("&Tema", "&Theme"));
    etiquetaTema->setBuddy(tema);
    connect(tema, &QComboBox::currentIndexChanged, this, [this](int opcion) {
        QApplication::setPalette(opcion == 0 ? paletaSistema : paletaTema(opcion == 2));
    });

    auto *identidad = new QVBoxLayout;
    identidad->setSpacing(2);
    identidad->addWidget(marca);
    identidad->addWidget(version);
    auto *cabecera = new QHBoxLayout;
    cabecera->addLayout(identidad, 1);
    cabecera->addWidget(etiquetaTema);
    cabecera->addWidget(tema);

    titulo = etiqueta();
    destacar(titulo, 4);
    detalle = etiqueta();
    detalle->setObjectName("detalle");
    seleccion = etiqueta();
    seleccion->setObjectName("seleccion");
    seleccion->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    avance = new QProgressBar;
    avance->setObjectName("avance");
    avance->setTextVisible(false);
    avance->setAccessibleName(texto("Avance de la preparación", "Preparation progress"));

    archivo = new QPushButton(texto("Elegir &archivo…", "Choose &file…"));
    carpeta = new QPushButton(texto("Elegir ca&rpeta…", "Choose f&older…"));
    connect(archivo, &QPushButton::clicked, this, [this] { elegir(false); });
    connect(carpeta, &QPushButton::clicked, this, [this] { elegir(true); });
    auto *importacion = new QHBoxLayout;
    importacion->addWidget(archivo);
    importacion->addWidget(carpeta);
    importacion->addStretch();

    nota = etiqueta();
    nota->setObjectName("aviso");
    error = etiqueta();
    error->setObjectName("error");
    error->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    destacar(error);

    auto *grupo = new QGroupBox(texto("Requisitos del equipo", "System requirements"));
    auto *tabla = new QGridLayout(grupo);
    tabla->setContentsMargins(14, 14, 14, 14);
    tabla->setHorizontalSpacing(20);
    tabla->setVerticalSpacing(8);
    const std::pair<const char *, QString> filas[] = {
        {"cpu", texto("Procesador", "Processor")}, {"gpu", "Vulkan"},
        {"herramientas", texto("Compilador", "Compiler")}, {"ram", texto("Memoria", "Memory")},
        {"disco", texto("Disco", "Disk")},
    };
    int fila = 0;
    for (const auto &[id, nombre] : filas) {
        auto *campo = etiqueta();
        campo->setObjectName(QString::fromLatin1(id));
        tabla->addWidget(etiqueta(nombre), fila, 0, Qt::AlignTop);
        tabla->addWidget(campo, fila++, 1);
        requisitos.insert(QString::fromLatin1(id), {campo});
    }
    tabla->setColumnStretch(1, 1);
    plan = etiqueta();
    tabla->addWidget(plan, fila++, 0, 1, 2);
    comprobar = new QPushButton(texto("Volver a &comprobar", "&Check again"));
    comprobar->setObjectName("comprobar");
    connect(comprobar, &QPushButton::clicked, this, [this] { arrancar(); });
    tabla->addWidget(comprobar, fila, 0, 1, 2, Qt::AlignLeft);

    auto *cuerpo = new QWidget;
    auto *contenido = new QVBoxLayout(cuerpo);
    contenido->setContentsMargins(0, 0, 4, 0);
    contenido->setSpacing(10);
    for (auto *widget : {titulo, detalle, seleccion})
        contenido->addWidget(widget);
    contenido->addWidget(avance);
    contenido->addLayout(importacion);
    contenido->addWidget(nota);
    contenido->addWidget(error);
    contenido->addSpacing(6);
    contenido->addWidget(grupo);
    contenido->addStretch();
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(cuerpo);

    verRegistro = new QPushButton(texto("Ver re&gistro", "View &log"));
    verRegistro->setObjectName("registro");
    connect(verRegistro, &QPushButton::clicked, this, &Ventana::abrirRegistro);
    detener = new QPushButton(texto("Ca&ncelar", "Ca&ncel"));
    detener->setObjectName("cancelar");
    connect(detener, &QPushButton::clicked, this, &Ventana::cancelar);
    connect(new QShortcut(QKeySequence(Qt::Key_Escape), this), &QShortcut::activated, detener, &QPushButton::click);
    principal = new QPushButton;
    principal->setObjectName("principal");
    connect(principal, &QPushButton::clicked, this, &Ventana::activar);
    auto *pie = new QHBoxLayout;
    pie->addWidget(verRegistro);
    pie->addStretch();
    pie->addWidget(detener);
    pie->addWidget(principal);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 18);
    layout->setSpacing(16);
    layout->addLayout(cabecera);
    auto *linea = new QFrame;
    linea->setFrameStyle(QFrame::HLine | QFrame::Sunken);
    layout->addWidget(linea);
    layout->addWidget(scroll, 1);
    layout->addLayout(pie);

    setTabOrder(tema, archivo);
    setTabOrder(archivo, carpeta);
    setTabOrder(carpeta, comprobar);
    setTabOrder(comprobar, verRegistro);
    setTabOrder(verRegistro, detener);
    setTabOrder(detener, principal);
    connect(&motor, &Motor::mensaje, this, &Ventana::recibir);
    connect(&motor, &Motor::terminado, this, &Ventana::finalizar);
    actualizar();
}

QString Ventana::texto(const char *es, const char *en) const
{
    return QString::fromUtf8(espanol ? es : en);
}

void Ventana::actualizar()
{
    const auto fase = estado.value("fase").toString();
    const auto ruta = rutaNueva.isEmpty() ? estado.value("ruta").toString() : rutaNueva;
    const bool reposo = accion.isEmpty();
    const bool preparando = accion == "preparar";
    const bool lista = fase == "lista" && rutaNueva.isEmpty();
    const bool continuar = fase == "pendiente" && rutaNueva.isEmpty();

    if (preparando) {
        titulo->setText(cancelando ? texto("Cancelando preparación…", "Cancelling preparation…")
                                   : texto("Preparando el juego", "Preparing the game"));
    } else if (accion == "requisitos") {
        titulo->setText(texto("Comprobando el equipo…", "Checking your system…"));
    } else if (accion == "jugar") {
        titulo->setText(texto("Juego abierto", "Game running"));
    } else if (reposo) {
        if (lista) {
            titulo->setText(texto("Listo para jugar", "Ready to play"));
            detalle->setText(texto("Payback 3 %1 está preparado en este equipo.", "Payback 3 %1 is ready on this computer.")
                                 .arg(estado.value("version").toString()));
        } else if (continuar) {
            titulo->setText(texto("Preparación pendiente", "Preparation pending"));
            detalle->setText(texto("Reanuda la preparación desde el último paso guardado.", "Resume preparation from the last saved step."));
        } else if (!rutaNueva.isEmpty()) {
            titulo->setText(texto("APK seleccionado", "APK selected"));
            detalle->setText(texto("Prepara el juego con los archivos seleccionados.", "Prepare the game from the selected files."));
        } else {
            titulo->setText(texto("Importa tus APK", "Import your APKs"));
            detalle->setText(texto("Elige un archivo .apk, .apks o .xapk, o la carpeta que contiene todos los APK.",
                                   "Choose an .apk, .apks or .xapk file, or the folder containing all the APKs."));
        }
    }

    QStringList admitidas;
    for (const auto &admitida : estado.value("admitidas").toArray())
        admitidas << admitida.toString();
    if (!admitidas.isEmpty())
        version->setText(texto("Versión de APK admitida  %1", "Supported APK version  %1").arg(admitidas.join(", ")));
    seleccion->setText(ruta);
    seleccion->setVisible(!ruta.isEmpty());
    error->setText(mensaje);
    error->setVisible(reposo && !mensaje.isEmpty());
    nota->setText(aviso);
    nota->setVisible(!aviso.isEmpty());
    archivo->setEnabled(reposo);
    carpeta->setEnabled(reposo);
    comprobar->setEnabled(reposo);
    avance->setVisible(preparando);
    detener->setVisible(preparando);
    detener->setEnabled(preparando && !cancelando);
    verRegistro->setVisible(!registro.isEmpty());
    principal->setText(lista ? texto("&Jugar", "&Play") : continuar ? texto("&Reanudar", "&Resume") : texto("&Preparar", "&Prepare"));
    const auto disponible = [this](const QString &id) { return requisitos.value(id).disponible; };
    const bool apto = comprobado && disponible("cpu") && disponible("gpu") &&
                      (lista || (disponible("herramientas") && disponible("ram")));
    principal->setEnabled(reposo && apto && (lista || continuar || !ruta.isEmpty()));
}

void Ventana::elegir(bool esCarpeta)
{
    auto *dialogo = new QFileDialog(this, esCarpeta ? texto("Elige la carpeta de los APK", "Choose the APK folder")
                                                   : texto("Elige el APK", "Choose the APK"), ultimaCarpeta);
    dialogo->setAttribute(Qt::WA_DeleteOnClose);
    dialogo->setOption(QFileDialog::DontUseNativeDialog);
    dialogo->setFileMode(esCarpeta ? QFileDialog::Directory : QFileDialog::ExistingFile);
    dialogo->setOption(QFileDialog::ShowDirsOnly, esCarpeta);
    if (!esCarpeta)
        dialogo->setNameFilter(texto("Archivos APK (*.apk *.apks *.xapk)", "APK files (*.apk *.apks *.xapk)"));
    dialogo->setLabelText(QFileDialog::Accept, texto("Elegir", "Choose"));
    dialogo->setLabelText(QFileDialog::Reject, texto("Cancelar", "Cancel"));
    dialogo->setLabelText(QFileDialog::FileName, esCarpeta ? texto("Carpeta", "Folder") : texto("Archivo", "File"));
    dialogo->setLabelText(QFileDialog::LookIn, texto("Buscar en", "Look in"));
    dialogo->setLabelText(QFileDialog::FileType, texto("Tipo", "File type"));
    connect(dialogo, &QFileDialog::fileSelected, this, [this](const QString &ruta) {
        rutaNueva = ruta;
        ultimaCarpeta = QFileInfo(ruta).absolutePath();
        mensaje.clear();
        aviso.clear();
        actualizar();
        principal->setFocus();
    });
    dialogo->open();
}

void Ventana::arrancar()
{
    iniciar("requisitos");
}

void Ventana::activar()
{
    if (estado.value("fase") == "lista" && rutaNueva.isEmpty())
        iniciar("jugar");
    else
        iniciar("preparar", rutaNueva);
}

void Ventana::iniciar(const QString &operacion, const QString &ruta)
{
    if (!accion.isEmpty())
        return;
    accion = operacion;
    resultado = -1;
    if (accion != "estado") {
        mensaje.clear();
        aviso.clear();
    }
    if (accion == "requisitos") {
        comprobado = false;
        for (auto &campo : requisitos) {
            campo.disponible = false;
            campo.detalle->setText(texto("Comprobando…", "Checking…"));
        }
        plan->clear();
    }
    detalle->setText(texto("Iniciando…", "Starting…"));
    avance->setRange(0, 0);
    actualizar();
    if (accion == "preparar")
        detener->setFocus();
    motor.iniciar(accion, ruta);
}

void Ventana::recibir(const QJsonObject &datos)
{
    const auto tipo = datos.value("tipo").toString();
    const auto id = datos.value("id").toString();
    const auto textoMotor = datos.value("detalle").toString();
    if (tipo == "estado" || tipo == "fin" || tipo == "error") {
        const auto rutaRegistro = datos.value("registro").toString();
        if (!rutaRegistro.isEmpty())
            registro = rutaRegistro;
    }
    if (tipo == "estado" || tipo == "fin") {
        estado = datos;
        if (tipo == "fin")
            resultado = datos.value("codigo").toInt();
    } else if (tipo == "requisito") {
        if (auto campo = requisitos.find(id); campo != requisitos.end()) {
            campo->disponible = datos.value("ok").toBool();
            campo->detalle->setText((campo->disponible ? texto("Disponible · ", "Available · ") :
                                                       texto("Revisar · ", "Check · ")) + textoMotor);
        }
    } else if (tipo == "plan") {
        plan->setText(textoMotor);
    } else if (tipo == "etapa") {
        if (id == "verificar" && !rutaNueva.isEmpty())
            estado.insert("ruta", std::exchange(rutaNueva, {}));
        if (!cancelando) {
            const QHash<QString, QString> etapas{
                {"verificar", texto("Verificando los APK…", "Checking the APKs…")},
                {"requisitos", texto("Comprobando los requisitos…", "Checking requirements…")},
                {"extraer", texto("Extrayendo el juego…", "Extracting the game…")},
                {"generar", texto("Generando el C++…", "Generating C++…")},
                {"compilar", texto("Recompilando el juego…", "Recompiling the game…")},
                {"enlazar", texto("Enlazando el juego…", "Linking the game…")},
                {"texturas", texto("Convirtiendo texturas a BC7…", "Converting textures to BC7…")},
                {"jugar", texto("Abriendo el juego…", "Starting the game…")},
            };
            detalle->setText(etapas.value(id, textoMotor));
            avance->setRange(0, 0);
        }
    } else if (tipo == "progreso" && !cancelando) {
        const auto total = datos.value("total").toInteger();
        const auto hecho = datos.value("hecho").toInteger();
        const auto fraccion = total > 0 ? double(qMin(hecho, total)) / double(total) : 1.0;
        avance->setRange(0, 100);
        avance->setValue(qRound(100 * fraccion));
        if (!textoMotor.isEmpty()) {
            auto contador = textoMotor;
            if (!espanol)
                contador.replace(" de ", " of ").replace(" texturas", " textures");
            detalle->setText(contador);
        }
    } else if (tipo == "error") {
        mensaje = textoMotor.section('\n', 0, 0);
    }
    actualizar();
}

void Ventana::finalizar(Motor::Salida salida, const QString &detalleMotor)
{
    const auto operacion = std::exchange(accion, {});
    const bool pedido = std::exchange(cancelando, false);
    if (cerrando) {
        close();
        return;
    }

    if (salida == Motor::Salida::NoInicia) {
        mensaje = texto("No se pudo iniciar el motor. %1", "Could not start the engine. %1").arg(detalleMotor);
    } else if (salida == Motor::Salida::Protocolo) {
        mensaje = texto("El motor envió un mensaje inválido o incompleto.", "The engine sent an invalid or incomplete message.");
    } else if (salida == Motor::Salida::Interrumpida && mensaje.isEmpty()) {
        mensaje = texto("El motor se cerró inesperadamente. Puedes volver a intentarlo.",
                        "The engine exited unexpectedly. You can try again.");
    } else if (salida == Motor::Salida::Normal && pedido && resultado == 130) {
        aviso = texto("Preparación cancelada. Puedes reanudarla cuando quieras.",
                      "Preparation cancelled. You can resume it at any time.");
    } else if (salida == Motor::Salida::Normal && resultado != 0 && mensaje.isEmpty()) {
        mensaje = texto("La operación terminó con el código %1.", "The operation ended with code %1.").arg(resultado);
    }

    if (operacion == "requisitos")
        comprobado = salida == Motor::Salida::Normal && resultado == 0;
    if ((operacion == "preparar" || operacion == "jugar") &&
        (salida == Motor::Salida::Protocolo || salida == Motor::Salida::Interrumpida)) {
        iniciar("estado");
        return;
    }
    actualizar();
    if (principal->isEnabled())
        principal->setFocus();
    else if (archivo->isEnabled())
        archivo->setFocus();
}

void Ventana::cancelar()
{
    if (accion.isEmpty() || cancelando)
        return;
    cancelando = true;
    detalle->setText(texto("Guardando las etapas terminadas…", "Keeping the completed steps…"));
    avance->setRange(0, 0);
    actualizar();
    motor.cancelar();
}

void Ventana::closeEvent(QCloseEvent *evento)
{
    if (accion.isEmpty()) {
        evento->accept();
        emit cerrada();
        return;
    }
    evento->ignore();
    cerrando = true;
    if (accion == "jugar")
        hide();
    else
        cancelar();
}

void Ventana::abrirRegistro()
{
    auto *dialogo = new QDialog(this);
    dialogo->setAttribute(Qt::WA_DeleteOnClose);
    dialogo->setWindowTitle(texto("Registro de fallos", "Failure log"));
    dialogo->resize(640, 440);
    auto *direccion = etiqueta(registro);
    direccion->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    auto *cuerpo = new QPlainTextEdit(texto("Leyendo registro…", "Reading log…"));
    cuerpo->setReadOnly(true);
    cuerpo->setAccessibleName(texto("Contenido del registro", "Log contents"));
    auto *botones = new QDialogButtonBox;
    botones->addButton(texto("&Cerrar", "&Close"), QDialogButtonBox::RejectRole);
    connect(botones, &QDialogButtonBox::rejected, dialogo, &QDialog::close);
    auto *layout = new QVBoxLayout(dialogo);
    layout->addWidget(direccion);
    layout->addWidget(cuerpo, 1);
    layout->addWidget(botones);
    auto *lectura = new QFutureWatcher<std::optional<ColaRegistro>>(dialogo);
    connect(lectura, &QFutureWatcherBase::finished, dialogo, [this, lectura, cuerpo] {
        const auto cola = lectura->result();
        if (!cola)
            cuerpo->setPlainText(texto("No se pudo abrir el registro.", "Could not open the log."));
        else
            cuerpo->setPlainText((cola->truncado ? texto("Últimos 64 KiB del registro.\n\n", "Last 64 KiB of the log.\n\n")
                                               : QString()) + cola->datos);
    });
    lectura->setFuture(QtConcurrent::run(leerRegistro, registro));
    dialogo->open();
}
