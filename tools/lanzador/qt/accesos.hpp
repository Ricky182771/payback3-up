#pragma once

#include "motor.hpp"

#include <QDialog>
#include <QHash>

class QLabel;
class QPushButton;

class Accesos : public QDialog {
    Q_OBJECT
public:
    Accesos(ComandoMotor comando, bool espanol, QWidget *padre);
    void consultar();

protected:
    void reject() override;

private:
    struct Fila {
        QLabel *estado;
        QPushButton *crear;
        QPushButton *quitar;
    };

    QString texto(const char *es, const char *en) const;
    void iniciar(const QString &accion, const QString &destino = {});
    void actualizar();

    Motor motor;
    const bool espanol;
    bool ocupado = false;
    bool cerrando = false;
    int codigo = -1;
    QString error;
    QJsonObject datos;
    QHash<QString, Fila> filas;
    QLabel *aviso;
};
