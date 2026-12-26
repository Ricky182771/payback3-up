#pragma once

#include "motor.hpp"

#include <QHash>
#include <QList>
#include <QWidget>

#include <array>

class QFileDialog;
class QLabel;
class QPushButton;
class QStringListModel;
class QTabWidget;
class QTreeWidget;
class QVBoxLayout;

QFileDialog *selectorCarpetaRadio(QWidget *padre, const QString &titulo, const QString &inicial, bool espanol);

class RadioConfig : public QWidget {
    Q_OBJECT

public:
    RadioConfig(ComandoMotor comando, bool espanol, int minimo, const QStringList &carpetas, const QStringList &nombres,
                bool listasInvalidas);
    ~RadioConfig() override;

    QVBoxLayout *camposLocales() const { return locales; }
    void mostrarFuente(const QString &fuente);
    void cambiarOpcionesLocales(const QJsonObject &opciones);
    void activarAnalisis(bool activar);
    bool listasDesiguales() const;

signals:
    void estacionesCambiadas(const QStringList &carpetas, const QStringList &nombres);

private:
    enum Grupo { Local, Estaciones };
    enum class Estado { Pendiente, Analizando, Listo, Cancelado, Error };
    struct Estacion { QString carpeta, nombre; };
    struct Analisis {
        Estado estado = Estado::Pendiente;
        QHash<int, QJsonObject> resultados;
        QHash<int, QStringList> rechazos;
    };

    QString texto(const char *es, const char *en) const;
    QString motivo(const QString &id) const;
    QString nombreCarpeta(const QString &ruta) const;
    void agregar();
    void renombrar();
    void mover(int cambio);
    void publicarEstaciones(int fila);
    void cargarFilas(int fila);
    void invalidar(int grupo);
    void programar();
    void iniciar();
    void actualizar();
    int fila() const;

    Motor *motor;
    const bool espanol;
    const int minimo;
    int totalNombres;
    bool listasInvalidas;
    QList<Estacion> estaciones;
    QJsonObject opcionesLocales;
    std::array<Analisis, 2> analisis;
    QTimer demora;
    int enCurso = -1;
    int codigo = -1;
    bool activo = false;

    QTabWidget *grupos;
    QVBoxLayout *locales;
    QTreeWidget *tabla;
    QStringListModel *rechazos;
    QWidget *detalle;
    QLabel *estado, *avisoListas;
    QPushButton *anadir, *quitar, *renombre, *arriba, *abajo, *alinear, *analizar, *cancelar;
};
