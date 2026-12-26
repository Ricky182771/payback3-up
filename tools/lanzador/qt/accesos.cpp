#include "accesos.hpp"

#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>

#include <utility>

Accesos::Accesos(ComandoMotor comando, bool espanol, QWidget *padre)
    : QDialog(padre), motor(std::move(comando)), espanol(espanol)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(texto("Accesos directos", "Shortcuts"));
    auto *layout = new QGridLayout(this);
    int indice = 0;
    for (auto [id, titulo] : {std::pair{"menu", texto("Menú de aplicaciones", "Applications menu")},
                              {"escritorio", texto("Escritorio", "Desktop")}}) {
        auto *nombre = new QLabel(titulo);
        auto *estado = new QLabel;
        auto *crear = new QPushButton;
        auto *quitar = new QPushButton(texto("Quitar", "Remove"));
        crear->setAutoDefault(false);
        quitar->setAutoDefault(false);
        crear->setObjectName("crearAcceso-" + QString(id));
        quitar->setObjectName("quitarAcceso-" + QString(id));
        layout->addWidget(nombre, indice, 0);
        layout->addWidget(estado, indice, 1);
        layout->addWidget(crear, indice, 2);
        layout->addWidget(quitar, indice++, 3);
        filas.insert(id, {estado, crear, quitar});
        connect(crear, &QPushButton::clicked, this, [this, id] { iniciar("accesos-crear", id); });
        connect(quitar, &QPushButton::clicked, this, [this, id] { iniciar("accesos-quitar", id); });
    }
    layout->setColumnStretch(1, 1);
    aviso = new QLabel;
    aviso->setTextFormat(Qt::PlainText);
    aviso->setWordWrap(true);
    layout->addWidget(aviso, indice++, 0, 1, 4);
    auto *botones = new QDialogButtonBox;
    botones->addButton(texto("Cerrar", "Close"), QDialogButtonBox::RejectRole);
    layout->addWidget(botones, indice, 0, 1, 4);
    connect(botones, &QDialogButtonBox::rejected, this, &Accesos::reject);
    connect(&motor, &Motor::mensaje, this, [this](const QJsonObject &mensaje) {
        const auto tipo = mensaje.value("tipo");
        if (tipo == "accesos")
            datos = mensaje;
        else if (tipo == "error")
            error = mensaje.value("detalle").toString();
        else if (tipo == "fin")
            codigo = mensaje.value("codigo").toInt();
    });
    connect(&motor, &Motor::terminado, this, [this](Motor::Salida salida, const QString &detalle) {
        ocupado = false;
        if (cerrando) {
            QDialog::reject();
            return;
        }
        if (salida != Motor::Salida::Normal || codigo != 0)
            aviso->setText(!error.isEmpty() ? error : !detalle.isEmpty() ? detalle :
                texto("No se pudo actualizar el acceso directo.", "The shortcut could not be updated."));
        actualizar();
    });
    actualizar();
}

QString Accesos::texto(const char *es, const char *en) const
{
    return QString::fromUtf8(espanol ? es : en);
}

void Accesos::consultar()
{
    iniciar("accesos-estado");
}

void Accesos::iniciar(const QString &accion, const QString &destino)
{
    ocupado = true;
    codigo = -1;
    error.clear();
    aviso->clear();
    actualizar();
    motor.iniciar(accion, {}, destino.isEmpty() ? QJsonObject() : QJsonObject{{"v", 1}, {"destino", destino}});
}

void Accesos::actualizar()
{
    for (auto [id, fila] : filas.asKeyValueRange()) {
        const auto estado = datos.value(id).toString();
        const bool reparar = estado == "reparar", listo = estado == "listo", ausente = estado == "ausente";
        fila.estado->setText(estado.isEmpty() ? QString() : listo ? texto("Creado", "Created") :
            reparar ? texto("Por reparar", "Needs repair") : ausente ? texto("Ausente", "Missing") :
            texto("Archivo existente", "Existing file"));
        fila.crear->setText(reparar ? texto("Reparar", "Repair") : texto("Crear", "Create"));
        fila.crear->setAccessibleName(fila.crear->text() + " · " +
            (id == "menu" ? texto("Menú de aplicaciones", "Applications menu") : texto("Escritorio", "Desktop")));
        fila.crear->setEnabled(!ocupado && (reparar || ausente));
        fila.quitar->setEnabled(!ocupado && (reparar || listo));
    }
    aviso->setVisible(!aviso->text().isEmpty());
}

void Accesos::reject()
{
    if (!ocupado) {
        QDialog::reject();
        return;
    }
    cerrando = true;
    motor.cancelar();
}
