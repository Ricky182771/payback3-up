#pragma once

#include "motor.hpp"

#include <QDialog>

class QComboBox;
class QLabel;
class QPushButton;

class Mantenimiento : public QDialog {
    Q_OBJECT
public:
    Mantenimiento(ComandoMotor comando, bool espanol, QWidget *padre);
    void listar();

protected:
    void reject() override;

private:
    QString texto(const char *es, const char *en) const;
    void iniciar(const QString &operacion, QJsonObject peticion = {});
    void recibir(const QJsonObject &datos);
    void finalizar(Motor::Salida salida, const QString &detalle);
    void confirmarPlan(const QJsonObject &datos);
    void informar(const QString &mensaje);
    void actualizar();

    Motor motor;
    const bool espanol;
    QString accion;
    QString operacionCache;
    QJsonObject datos;
    QString error;
    int codigo = -1;
    bool cerrando = false;
    QWidget *contenido;
    QComboBox *versiones;
    QPushButton *restaurar;
    QPushButton *detener;
    QLabel *estado;
};
