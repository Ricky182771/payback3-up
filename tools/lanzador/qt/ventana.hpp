#pragma once

#include "motor.hpp"

#include <QHash>
#include <QPalette>
#include <QWidget>

class QCloseEvent;
class QLabel;
class QProgressBar;
class QPushButton;

class Ventana : public QWidget {
    Q_OBJECT

public:
    Ventana(ComandoMotor comando, const QString &ruta, bool espanol);
    void arrancar();

signals:
    void cerrada();

protected:
    void closeEvent(QCloseEvent *evento) override;

private:
    struct Requisito {
        QLabel *detalle;
        bool disponible = false;
    };

    QString texto(const char *es, const char *en) const;
    void actualizar();
    void elegir(bool carpeta);
    void activar();
    void iniciar(const QString &operacion, const QString &ruta = {});
    void recibir(const QJsonObject &datos);
    void finalizar(Motor::Salida salida, const QString &detalle);
    void cancelar();
    void abrirRegistro();

    Motor motor;
    const bool espanol;
    const QPalette paletaSistema;
    QJsonObject estado;
    QHash<QString, Requisito> requisitos;
    QString accion;
    QString rutaNueva;
    QString ultimaCarpeta;
    QString mensaje;
    QString aviso;
    QString registro;
    int resultado = -1;
    bool comprobado = false;
    bool cancelando = false;
    bool cerrando = false;

    QLabel *version;
    QLabel *titulo;
    QLabel *detalle;
    QLabel *seleccion;
    QLabel *error;
    QLabel *nota;
    QLabel *plan;
    QProgressBar *avance;
    QPushButton *archivo;
    QPushButton *carpeta;
    QPushButton *comprobar;
    QPushButton *verRegistro;
    QPushButton *detener;
    QPushButton *principal;
};
