#pragma once

#include <QJsonObject>
#include <QProcess>
#include <QTimer>

struct ComandoMotor {
    QString ejecutable;
    QStringList argumentos;
};

class Motor : public QObject {
    Q_OBJECT

public:
    enum class Salida { Normal, NoInicia, Protocolo, Interrumpida };

    explicit Motor(ComandoMotor comando, QObject *padre = nullptr);
    void iniciar(const QString &accion, const QString &ruta = {}, const QJsonObject &peticion = {});
    void cancelar();

signals:
    void mensaje(const QJsonObject &datos);
    void terminado(Motor::Salida salida, const QString &detalle);

private:
    void leer();
    void finalizar(int codigo, QProcess::ExitStatus salida);

    ComandoMotor comando;
    QProcess proceso;
    QTimer limiteCancelacion;
    QByteArray pendiente;
    bool protocoloInvalido = false;
    int codigoFin = -1;
};
