#include "radio_config.hpp"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QLabel>
#include <QListView>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStringListModel>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <utility>

QFileDialog *selectorCarpetaRadio(QWidget *padre, const QString &titulo, const QString &inicial, bool espanol)
{
    auto *selector = new QFileDialog(padre, titulo, inicial);
    selector->setAttribute(Qt::WA_DeleteOnClose);
    selector->setOptions(QFileDialog::DontUseNativeDialog | QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    selector->setFileMode(QFileDialog::Directory);
    selector->setLabelText(QFileDialog::Accept, espanol ? "Elegir" : "Choose");
    selector->setLabelText(QFileDialog::Reject, espanol ? "Cancelar" : "Cancel");
    selector->setLabelText(QFileDialog::FileName, espanol ? "Carpeta" : "Folder");
    selector->setLabelText(QFileDialog::LookIn, espanol ? "Buscar en" : "Look in");
    return selector;
}

RadioConfig::RadioConfig(ComandoMotor comando, bool espanol, int minimo, const QStringList &carpetas,
                         const QStringList &nombres, bool listasConErrores)
    : motor(new Motor(std::move(comando))), espanol(espanol), minimo(minimo), totalNombres(nombres.size()),
      listasInvalidas(listasConErrores)
{
    for (qsizetype i = 0; i < carpetas.size(); ++i)
        estaciones.append({carpetas[i], nombres.value(i)});

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    grupos = new QTabWidget;
    grupos->setObjectName("gruposRadio");
    auto *local = new QWidget;
    locales = new QVBoxLayout(local);
    auto *personal = new QWidget;
    auto *personalLayout = new QVBoxLayout(personal);

    avisoListas = new QLabel;
    avisoListas->setTextFormat(Qt::PlainText);
    avisoListas->setWordWrap(true);
    avisoListas->setObjectName("avisoListasRadio");
    alinear = new QPushButton(texto("Alinear listas", "Align lists"));
    alinear->setObjectName("alinearRadio");
    personalLayout->addWidget(avisoListas);
    personalLayout->addWidget(alinear, 0, Qt::AlignLeft);

    tabla = new QTreeWidget;
    tabla->setObjectName("estacionesRadio");
    tabla->setAccessibleName(texto("Estaciones propias", "Custom stations"));
    tabla->setColumnCount(4);
    tabla->setHeaderLabels({texto("Estación", "Station"), texto("Carpeta", "Folder"), texto("Canciones", "Tracks"),
                            texto("Estado", "Status")});
    tabla->setRootIsDecorated(false);
    tabla->setUniformRowHeights(true);
    tabla->setMinimumHeight(115);
    tabla->header()->setStretchLastSection(false);
    tabla->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    tabla->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    tabla->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    tabla->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    personalLayout->addWidget(tabla, 1);

    auto *acciones = new QHBoxLayout;
    const auto boton = [this, acciones](const char *id, const char *es, const char *en) {
        auto *b = new QPushButton(texto(es, en));
        b->setObjectName(id);
        b->setAutoDefault(false);
        acciones->addWidget(b);
        return b;
    };
    anadir = boton("anadirEstacion", "Agregar carpeta…", "Add folder…");
    quitar = boton("quitarEstacion", "Quitar", "Remove");
    quitar->setToolTip(texto("Quita la estación de la lista y conserva sus archivos.",
                            "Remove the station from the list and keep its files."));
    renombre = boton("renombrarEstacion", "Renombrar…", "Rename…");
    arriba = boton("subirEstacion", "Subir", "Move up");
    abajo = boton("bajarEstacion", "Bajar", "Move down");
    acciones->addStretch();
    personalLayout->addLayout(acciones);

    grupos->addTab(local, texto("Música local", "Local music"));
    grupos->addTab(personal, texto("Estaciones", "Stations"));
    layout->addWidget(grupos, 1);

    auto *pie = new QHBoxLayout;
    estado = new QLabel;
    estado->setObjectName("estadoRadio");
    estado->setTextFormat(Qt::PlainText);
    estado->setWordWrap(true);
    analizar = new QPushButton(texto("Analizar carpetas", "Scan folders"));
    analizar->setObjectName("analizarRadio");
    cancelar = new QPushButton(texto("Cancelar análisis", "Cancel scan"));
    cancelar->setObjectName("cancelarRadio");
    for (auto *b : {alinear, analizar, cancelar})
        b->setAutoDefault(false);
    pie->addWidget(estado, 1);
    pie->addWidget(analizar);
    pie->addWidget(cancelar);
    layout->addLayout(pie);

    detalle = new QWidget;
    auto *detalleLayout = new QVBoxLayout(detalle);
    detalleLayout->setContentsMargins(0, 0, 0, 0);
    auto *tituloDetalle = new QLabel(texto("Archivos y carpetas omitidos", "Skipped files and folders"));
    auto *lista = new QListView;
    lista->setObjectName("rechazosRadio");
    lista->setAccessibleName(tituloDetalle->text());
    lista->setUniformItemSizes(true);
    lista->setMinimumHeight(72);
    lista->setMaximumHeight(110);
    rechazos = new QStringListModel(lista);
    lista->setModel(rechazos);
    lista->setEditTriggers(QAbstractItemView::NoEditTriggers);
    detalleLayout->addWidget(tituloDetalle);
    detalleLayout->addWidget(lista);
    layout->addWidget(detalle);

    connect(anadir, &QPushButton::clicked, this, &RadioConfig::agregar);
    connect(quitar, &QPushButton::clicked, this, [this] {
        const int seleccion = fila();
        if (seleccion >= 0) {
            estaciones.removeAt(seleccion);
            publicarEstaciones(qMin(seleccion, int(estaciones.size()) - 1));
        }
    });
    connect(renombre, &QPushButton::clicked, this, &RadioConfig::renombrar);
    connect(arriba, &QPushButton::clicked, this, [this] { mover(-1); });
    connect(abajo, &QPushButton::clicked, this, [this] { mover(1); });
    connect(tabla, &QTreeWidget::currentItemChanged, this, &RadioConfig::actualizar);
    connect(tabla, &QTreeWidget::itemDoubleClicked, this, &RadioConfig::renombrar);
    connect(alinear, &QPushButton::clicked, this, [this] {
        listasInvalidas = false;
        publicarEstaciones(fila());
    });
    connect(grupos, &QTabWidget::currentChanged, this, [this] {
        actualizar();
        programar();
    });
    connect(analizar, &QPushButton::clicked, this, [this] { invalidar(grupos->currentIndex()); });
    connect(cancelar, &QPushButton::clicked, this, [this] {
        if (enCurso < 0 || analisis[enCurso].estado != Estado::Analizando)
            return;
        analisis[enCurso] = {Estado::Cancelado, {}, {}};
        motor->cancelar();
        actualizar();
    });
    demora.setSingleShot(true);
    demora.setInterval(220);
    connect(&demora, &QTimer::timeout, this, &RadioConfig::iniciar);
    connect(motor, &Motor::mensaje, this, [this](const QJsonObject &datos) {
        if (enCurso < 0 || analisis[enCurso].estado != Estado::Analizando)
            return;
        const auto tipo = datos.value("tipo");
        const int indice = datos.value("indice").toInt();
        auto &informe = analisis[enCurso];
        if (tipo == "radio-resultado")
            informe.resultados.insert(indice, datos);
        else if (tipo == "radio-rechazo") {
            auto ruta = QDir::toNativeSeparators(datos.value("ruta").toString());
            auto razon = motivo(datos.value("motivo").toString());
            informe.rechazos[indice].append(ruta.isEmpty() ? razon : razon + " · " + ruta);
        } else if (tipo == "fin")
            codigo = datos.value("codigo").toInt(-1);
    });
    connect(motor, &Motor::terminado, this, [this](Motor::Salida salida, const QString &) {
        auto &informe = analisis[std::exchange(enCurso, -1)];
        if (informe.estado == Estado::Analizando)
            informe.estado = salida == Motor::Salida::Normal && codigo == 0 ? Estado::Listo : Estado::Error;
        actualizar();
        programar();
    });
    cargarFilas(estaciones.isEmpty() ? -1 : 0);
}

RadioConfig::~RadioConfig()
{
    if (enCurso < 0) {
        delete motor;
    } else {
        // El motor recibe el cierre de stdin y recoge el escáner aunque se cierre la ventana de configuración.
        motor->disconnect(this);
        connect(motor, &Motor::terminado, motor, &QObject::deleteLater);
        motor->cancelar();
    }
}

QString RadioConfig::texto(const char *es, const char *en) const
{
    return QString::fromUtf8(espanol ? es : en);
}

QString RadioConfig::motivo(const QString &id) const
{
    static constexpr struct Motivo { const char *id, *es, *en; } motivos[] = {
        {"carpeta_ausente", "Carpeta borrada o unidad desconectada", "Folder missing or drive disconnected"},
        {"no_es_carpeta", "La ruta no es una carpeta", "The path is not a folder"},
        {"carpeta_inaccesible", "No se pudo leer la carpeta", "Could not read the folder"},
        {"archivo_inaccesible", "No se pudo leer el archivo", "Could not read the file"},
        {"enlace", "Enlace omitido", "Link skipped"},
        {"formato", "Formato no compatible", "Unsupported format"},
        {"vacio", "Archivo vacío", "Empty file"},
        {"audio_invalido", "Audio dañado o sin duración válida", "Damaged audio or no valid duration"},
        {"fallo_reproduccion", "Falló la reproducción", "Playback failed"},
        {"carpeta", "Carpeta no disponible", "Folder unavailable"},
        {"sin_canciones", "Sin canciones válidas", "No valid tracks"},
    };
    if (id == "minimo")
        return texto("Mínimo %1", "At least %1 required").arg(minimo);
    for (const auto &item : motivos)
        if (id == QLatin1String(item.id))
            return texto(item.es, item.en);
    return {};
}

QString RadioConfig::nombreCarpeta(const QString &ruta) const
{
    const auto nombre = QFileInfo(QDir::cleanPath(ruta)).fileName();
    return nombre.isEmpty() ? QDir::toNativeSeparators(ruta) : nombre;
}

int RadioConfig::fila() const
{
    return tabla->indexOfTopLevelItem(tabla->currentItem());
}

bool RadioConfig::listasDesiguales() const
{
    return estaciones.size() != totalNombres;
}

void RadioConfig::mostrarFuente(const QString &fuente)
{
    if (fuente == "local")
        grupos->setCurrentIndex(Local);
    else if (fuente == "estaciones")
        grupos->setCurrentIndex(Estaciones);
}

void RadioConfig::cambiarOpcionesLocales(const QJsonObject &opciones)
{
    const bool cambioCarpeta = opciones.value("radio.carpeta") != opcionesLocales.value("radio.carpeta") ||
        opciones.value("radio.incluir_subcarpetas") != opcionesLocales.value("radio.incluir_subcarpetas");
    opcionesLocales = opciones;
    if (cambioCarpeta)
        invalidar(Local);
}

void RadioConfig::activarAnalisis(bool activar)
{
    activo = activar;
    if (activo)
        programar();
}

void RadioConfig::agregar()
{
    auto *selector = selectorCarpetaRadio(this, texto("Elegir carpeta de estación", "Choose station folder"),
                                          QDir::homePath(), espanol);
    connect(selector, &QFileDialog::fileSelected, this, [this](const QString &ruta) {
        estaciones.append({ruta, nombreCarpeta(ruta)});
        publicarEstaciones(estaciones.size() - 1);
    });
    selector->open();
}

void RadioConfig::renombrar()
{
    const int seleccion = fila();
    if (seleccion < 0 || !renombre->isEnabled())
        return;
    auto &estacion = estaciones[seleccion];
    bool aceptar = false;
    const auto nombre = QInputDialog::getText(this, texto("Renombrar estación", "Rename station"),
        texto("Nombre de la estación", "Station name"), QLineEdit::Normal,
        estacion.nombre.isEmpty() ? nombreCarpeta(estacion.carpeta) : estacion.nombre, &aceptar);
    if (aceptar && nombre != estacion.nombre) {
        estacion.nombre = nombre;
        publicarEstaciones(seleccion);
    }
}

void RadioConfig::mover(int cambio)
{
    const int origen = fila(), destino = origen + cambio;
    if (origen >= 0 && destino >= 0 && destino < estaciones.size()) {
        estaciones.move(origen, destino);
        publicarEstaciones(destino);
    }
}

void RadioConfig::publicarEstaciones(int seleccion)
{
    totalNombres = estaciones.size();
    QStringList carpetas, nombres;
    for (const auto &estacion : estaciones) {
        carpetas << estacion.carpeta;
        nombres << estacion.nombre;
    }
    cargarFilas(seleccion);
    invalidar(Estaciones);
    emit estacionesCambiadas(carpetas, nombres);
}

void RadioConfig::cargarFilas(int seleccion)
{
    {
        const QSignalBlocker silencio(tabla);
        tabla->clear();
        for (const auto &estacion : estaciones) {
            const auto carpeta = QDir::toNativeSeparators(estacion.carpeta);
            const auto nombre = estacion.nombre.isEmpty() ? nombreCarpeta(estacion.carpeta) : estacion.nombre;
            auto *fila = new QTreeWidgetItem(tabla, {nombre, carpeta});
            fila->setToolTip(0, nombre);
            fila->setToolTip(1, carpeta);
        }
        if (seleccion >= 0)
            tabla->setCurrentItem(tabla->topLevelItem(seleccion));
    }
    if (listasInvalidas) {
        avisoListas->setText(texto("Hay una lista de estaciones inválida en port.toml. Alinéala para corregirla.",
                                   "A station list in port.toml is invalid. Align the lists to fix it."));
    } else if (listasDesiguales()) {
        avisoListas->setText(texto("Hay %1 carpetas y %2 nombres en port.toml. Al alinear, se usan nombres de carpeta donde falten y se descartan los nombres sobrantes.",
                                    "port.toml has %1 folders and %2 names. Aligning uses folder names for missing entries and drops extra names.")
                              .arg(estaciones.size()).arg(totalNombres));
    }
    actualizar();
}

void RadioConfig::invalidar(int grupo)
{
    if (enCurso == grupo && analisis[grupo].estado == Estado::Analizando)
        motor->cancelar();
    analisis[grupo] = {};
    actualizar();
    programar();
}

void RadioConfig::programar()
{
    if (activo && enCurso < 0 && analisis[grupos->currentIndex()].estado == Estado::Pendiente)
        demora.start();
}

void RadioConfig::iniciar()
{
    const int grupo = grupos->currentIndex();
    if (!activo || enCurso >= 0 || analisis[grupo].estado != Estado::Pendiente)
        return;
    QJsonObject opciones = opcionesLocales;
    if (grupo == Estaciones && !estaciones.isEmpty()) {
        QJsonArray carpetas, nombres;
        for (const auto &estacion : estaciones) {
            carpetas.append(estacion.carpeta);
            nombres.append(estacion.nombre);
        }
        opciones = {{"radio.carpetas_estaciones", carpetas}, {"radio.nombres_estaciones", nombres}};
    } else if (grupo == Estaciones) {
        analisis[grupo].estado = Estado::Listo;
        actualizar();
        return;
    }
    enCurso = grupo;
    codigo = -1;
    analisis[grupo].estado = Estado::Analizando;
    actualizar();
    motor->iniciar("radio-analizar", {}, {{"v", 1}, {"grupo", grupo == Local ? "local" : "estaciones"}, {"opciones", opciones}});
}

void RadioConfig::actualizar()
{
    const int seleccion = fila();
    const bool editar = !listasDesiguales() && !listasInvalidas;
    avisoListas->setVisible(!editar);
    alinear->setVisible(!editar);
    anadir->setEnabled(editar);
    quitar->setEnabled(editar && seleccion >= 0);
    renombre->setEnabled(editar && seleccion >= 0);
    arriba->setEnabled(editar && seleccion > 0);
    abajo->setEnabled(editar && seleccion >= 0 && seleccion + 1 < estaciones.size());

    const auto &estacionesAnalizadas = analisis[Estaciones];
    for (int i = 0; i < tabla->topLevelItemCount(); ++i) {
        auto *item = tabla->topLevelItem(i);
        const auto resultado = estacionesAnalizadas.resultados.value(i);
        const bool disponible = estacionesAnalizadas.estado == Estado::Listo && !resultado.isEmpty();
        item->setText(2, disponible ? locale().toString(resultado.value("cantidad").toInteger()) : QString("—"));
        const auto razon = resultado.value("motivo").toString();
        item->setText(3, disponible ? (razon.isEmpty() ? texto("Disponible", "Available") : motivo(razon)) : QString());
    }

    const int grupo = grupos->currentIndex();
    const auto &informe = analisis[grupo];
    const auto resultado = informe.resultados.value(-1);
    QString resumen;
    switch (informe.estado) {
    case Estado::Pendiente:
        resumen = texto("Análisis pendiente", "Scan pending");
        break;
    case Estado::Analizando:
        resumen = texto("Analizando carpetas…", "Scanning folders…");
        break;
    case Estado::Cancelado:
        resumen = texto("Análisis cancelado", "Scan canceled");
        break;
    case Estado::Error:
        resumen = texto("No se pudo completar el análisis.", "Could not complete the scan.");
        break;
    case Estado::Listo:
        if (grupo == Local) {
            const auto cantidad = resultado.value("cantidad").toInteger();
            resumen = (cantidad == 1 ? texto("%1 canción válida", "%1 valid track") : texto("%1 canciones válidas", "%1 valid tracks"))
                      .arg(locale().toString(cantidad));
            if (const auto razon = motivo(resultado.value("motivo").toString()); !razon.isEmpty())
                resumen += " · " + razon;
        } else {
            resumen = estaciones.isEmpty() ? texto("Agrega una carpeta por estación.", "Add one folder per station.") :
                texto("Cada estación necesita al menos %1 canciones válidas.",
                      "Each station needs at least %1 valid tracks.").arg(minimo);
        }
        break;
    }
    estado->setText(resumen);
    const bool analizando = informe.estado == Estado::Analizando;
    analizar->setVisible(!analizando);
    analizar->setEnabled(grupo == Local || !estaciones.isEmpty());
    cancelar->setVisible(analizando);
    const auto omitidos = informe.estado == Estado::Listo ? informe.rechazos.value(grupo == Local ? -1 : seleccion) : QStringList();
    if (rechazos->stringList() != omitidos)
        rechazos->setStringList(omitidos);
    detalle->setVisible(!omitidos.isEmpty());
}
