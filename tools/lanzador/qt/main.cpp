#include "ventana.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QLocale>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("Payback 3 UP");
    app.setDesktopFileName("payback3-up");
    app.setStyle("Fusion");
    app.setQuitOnLastWindowClosed(false);

    const bool espanol = QLocale::system().language() == QLocale::Spanish;
    QCommandLineParser argumentos;
    argumentos.addHelpOption();
    argumentos.addOption({"motor", espanol ? "Ruta al motor del lanzador." : "Path to the launcher engine.", "path"});
    argumentos.addPositionalArgument("APK", espanol ? "Archivo o carpeta de APK." : "APK file or folder.", "[APK]");
    argumentos.process(app);
    ComandoMotor motor{argumentos.value("motor"), {}};
#ifdef Q_OS_WIN
    if (motor.ejecutable.isEmpty()) {   // instalado: el motor y su Python van junto a este programa
        const QDir carpeta(QCoreApplication::applicationDirPath());
        motor = {carpeta.filePath("python/python.exe"), {"-I", "-X", "utf8", carpeta.filePath("motor/bin/payback3-up")}};
    }
#endif
    if (motor.ejecutable.isEmpty() || argumentos.positionalArguments().size() > 1)
        argumentos.showHelp(2);
    Ventana ventana(motor, argumentos.positionalArguments().value(0), espanol);
    QObject::connect(&ventana, &Ventana::cerrada, &app, &QApplication::quit);
    ventana.show();
    ventana.arrancar();
    return app.exec();
}
