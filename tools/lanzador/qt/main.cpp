#include "ventana.hpp"

#include <QApplication>
#include <QCommandLineParser>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("Payback 3 UP");
    app.setDesktopFileName("payback3");
    app.setStyle("Fusion");
    app.setQuitOnLastWindowClosed(false);

    const bool espanol = QLocale::system().language() == QLocale::Spanish;
    QTranslator controles;
    if (espanol && controles.load(QLocale::system(), "qtbase", "_", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(&controles);
    QCommandLineParser argumentos;
    argumentos.addHelpOption();
    argumentos.addOption({"motor", espanol ? "Ruta al motor del lanzador." : "Path to the launcher engine.", "path"});
    argumentos.addPositionalArgument("APK", espanol ? "Archivo o carpeta de APK." : "APK file or folder.", "[APK]");
    argumentos.process(app);
    if (argumentos.value("motor").isEmpty() || argumentos.positionalArguments().size() > 1)
        argumentos.showHelp(2);
    Ventana ventana({argumentos.value("motor"), {}}, argumentos.positionalArguments().value(0), espanol);
    QObject::connect(&ventana, &Ventana::cerrada, &app, &QApplication::quit);
    ventana.show();
    ventana.arrancar();
    return app.exec();
}
