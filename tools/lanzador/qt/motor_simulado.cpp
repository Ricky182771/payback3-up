#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <chrono>
#include <cstdio>
#include <iostream>
#include <thread>

namespace {
const QStringList etapas{"verificar", "requisitos", "extraer", "generar", "compilar", "enlazar", "texturas"};

void escribir(const QByteArray &datos)
{
    std::cout.write(datos.constData(), datos.size());
    std::cout.flush();
}

void enviar(const QString &tipo, QJsonObject datos = {})
{
    datos.insert("v", 1);
    datos.insert("tipo", tipo);
    escribir(QJsonDocument(datos).toJson(QJsonDocument::Compact) + '\n');
}

void guardar(const QString &ruta, const QByteArray &datos)
{
    QFile fichero(ruta);
    if (fichero.open(QIODevice::WriteOnly))
        fichero.write(datos);
}

QByteArray cargar(const QString &ruta)
{
    QFile fichero(ruta);
    return fichero.open(QIODevice::ReadOnly) ? fichero.readAll() : QByteArray();
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() < 3 || args.at(1) != "--lanzador-interno")
        return 2;

    const auto operacion = args.at(2);
    const auto home = qEnvironmentVariable("PB3_PRUEBA_HOME");
    const auto modo = qEnvironmentVariable("PB3_PRUEBA_MODO");
    const auto detener = qEnvironmentVariable("PB3_PRUEBA_ETAPA");
    const auto ficheroRuta = home + "/ruta";
    const auto ficheroEtapa = home + "/pasos";
    const auto ficheroLog = home + "/registro á.txt";
    auto ruta = QString::fromUtf8(cargar(ficheroRuta));
    auto hecho = cargar(ficheroEtapa).size();

    const auto estado = [&] {
        const auto fase = hecho == etapas.size() ? "lista" : ruta.isEmpty() ? "sin_apk" : "pendiente";
        return QJsonObject{{"fase", fase}, {"version", "3.0.5"}, {"admitidas", QJsonArray{"3.0.5"}},
                           {"ruta", hecho == etapas.size() ? QString() : ruta},
                           {"registro", QFile::exists(ficheroLog) ? ficheroLog : QString()}};
    };
    const auto fin = [&](int codigo) {
        auto datos = estado();
        datos.insert("codigo", codigo);
        enviar("fin", datos);
        return codigo;
    };

    if (operacion == "estado")
        return fin(0);
    if (operacion == "requisitos") {
        enviar("estado", estado());
        for (const auto &id : {"cpu", "gpu", "herramientas", "ram", "disco"})
            enviar("requisito", {{"id", id}, {"ok", true}, {"detalle", "Prueba"}});
        return fin(0);
    }
    if (operacion == "jugar") {
        guardar(home + "/jugo", "1");
        if (modo == "jugando")
            std::this_thread::sleep_for(std::chrono::milliseconds(600));
        return fin(hecho == etapas.size() ? 0 : 1);
    }
    if (operacion != "preparar")
        return fin(2);

    if (args.size() == 4) {
        ruta = args.at(3);
        guardar(ficheroRuta, ruta.toUtf8());
    }
    if (modo == "error") {
        guardar(ficheroLog, QByteArray(65536, ' ') + "\nDiagnóstico simulado con acentos");
        enviar("error", {{"detalle", "No hay espacio en disco."}, {"registro", ficheroLog}});
        return fin(1);
    }
    if (modo == "incompleto") {
        escribir("{\"v\":1,\"tipo\":\"fin\"");
        return 0;
    }
    if (modo == "salida")
        return 0;

    for (; hecho < etapas.size(); ++hecho) {
        const auto id = etapas.at(hecho);
        enviar("etapa", {{"id", id}, {"detalle", id}});
        if (id == detener) {
            const QJsonObject datos{{"v", 1}, {"tipo", "progreso"}, {"id", id},
                                    {"hecho", 2}, {"total", 5}, {"detalle", "2 de 5"}};
            const auto mensaje = QJsonDocument(datos).toJson(QJsonDocument::Compact);
            escribir(mensaje.left(10));
            escribir(mensaje.mid(10));
            escribir("\n");
            if (std::cin.get() == EOF)
                return fin(130);
            return fin(1);
        }
        guardar(ficheroEtapa, QByteArray(hecho + 1, '1'));
    }
    return fin(0);
}
