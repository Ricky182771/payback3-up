#include "ventana.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTemporaryDir>
#include <QToolButton>
#include <QUrl>
#include <QtTest>

#include <algorithm>
#include <memory>

namespace {
ComandoMotor comando()
{
    auto ejecutable = QCoreApplication::applicationDirPath() + "/motor_simulado";
#ifdef Q_OS_WIN
    ejecutable += ".exe";
#endif
    return {ejecutable, {}};
}
}

class PruebaVentana : public QObject {
    Q_OBJECT

private slots:
    void init()
    {
        home = std::make_unique<QTemporaryDir>();
        QVERIFY(home->isValid());
        qputenv("PB3_PRUEBA_HOME", home->path().toUtf8());
        qputenv("HOME", home->path().toUtf8());
        qputenv("USERPROFILE", home->path().toUtf8());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, home->filePath("ajustes"));
        qunsetenv("PB3_PRUEBA_MODO");
        qunsetenv("PB3_PRUEBA_ETAPA");
    }

    void cleanup()
    {
        QDesktopServices::unsetUrlHandler("file");
    }

    void requisitosYPlan()
    {
        Ventana ventana(comando(), home->filePath("original.apk"), true);
        ventana.show();
        ventana.arrancar();
        auto *principal = ventana.findChild<QPushButton *>("principal");
        auto *impedimento = ventana.findChild<QLabel *>("impedimento");
        QCOMPARE(impedimento->text(), "Comprobando los requisitos…");
        QTRY_VERIFY(principal->isEnabled());
        QVERIFY(!impedimento->isVisible());
        for (const auto &id : {"cpu", "gpu", "herramientas", "disco", "ram"}) {
            auto *estado = ventana.findChild<QLabel *>(id);
            const auto estadoEsperado = estado->objectName() == "ram" ? "Aviso · " : "Listo · ";
            QVERIFY(estado->text().startsWith(estadoEsperado));
            QVERIFY(!ventana.findChild<QLabel *>(estado->objectName() + "Icono")->pixmap().isNull());
        }
        auto *plan = ventana.findChild<QLabel *>("plan");
        QCOMPARE(plan->text(), "Se usarán 3 de 8 hilos para compilar");
        auto *detalles = ventana.findChild<QToolButton *>("detallesPlan");
        auto *calculo = ventana.findChild<QLabel *>("calculo");
        QVERIFY(detalles->isVisible());
        QVERIFY(!calculo->isVisible());
        detalles->setFocus();
        QTest::keyClick(detalles, Qt::Key_Space);
        QVERIFY(calculo->isVisible());
        QVERIFY(calculo->text().contains("600 MiB por tarea"));
        QTest::keyClick(detalles, Qt::Key_Space);
        QVERIFY(!calculo->isVisible());

        const auto listo = ventana.findChild<QLabel *>("cpuIcono")->pixmap().toImage();
        const auto aviso = ventana.findChild<QLabel *>("ramIcono")->pixmap().toImage();
        QVERIFY(listo != aviso);
        qputenv("PB3_PRUEBA_MODO", "falta");
        auto *comprobar = ventana.findChild<QPushButton *>("comprobar");
        comprobar->click();
        QTRY_VERIFY(comprobar->isEnabled());
        QVERIFY(!principal->isEnabled());
        QVERIFY(impedimento->isVisible());
        QCOMPARE(impedimento->text(), "Falta resolver: Procesador.");
        QVERIFY(ventana.findChild<QLabel *>("cpu")->text().startsWith("Falta · "));
        const auto falta = ventana.findChild<QLabel *>("cpuIcono")->pixmap().toImage();
        QVERIFY(falta != listo && falta != aviso);
    }

    void idiomaPersistente()
    {
        {
            Ventana ventana(comando(), {}, false);
            ventana.show();
            ventana.arrancar();
            auto *comprobar = ventana.findChild<QPushButton *>("comprobar");
            QTRY_VERIFY(comprobar->isEnabled());
            auto *idioma = ventana.findChild<QComboBox *>("idioma");
            auto *version = ventana.findChild<QLabel *>("version");
            auto *afiliacion = ventana.findChild<QLabel *>("afiliacion");
            auto *impedimento = ventana.findChild<QLabel *>("impedimento");
            auto *principal = ventana.findChild<QPushButton *>("principal");
            auto *plan = ventana.findChild<QLabel *>("plan");
            auto *tema = ventana.findChild<QComboBox *>("tema");
            tema->setFocus();
            QTest::keyClick(tema, Qt::Key_Tab);
            QVERIFY(idioma->hasFocus());
            QCOMPARE(idioma->currentText(), "System");
            QCOMPARE(idioma->itemText(1), "Español");
            QCOMPARE(idioma->itemText(2), "English");
            QCOMPARE(version->text(), "Supported APK version: 3.0.5");
            QCOMPARE(afiliacion->text(), "Unofficial port. Not affiliated with Apex Designs.");
            QCOMPARE(plan->text(), "3 of 8 threads will be used to compile");
            QVERIFY(!principal->isEnabled());
            QCOMPARE(impedimento->text(), "Choose an APK file or folder.");

            idioma->setCurrentIndex(1);
            QCOMPARE(version->text(), "Versión de APK admitida: 3.0.5");
            QCOMPARE(afiliacion->text(), "Port no oficial. No está afiliado a Apex Designs.");
            QCOMPARE(impedimento->text(), "Elige un archivo o una carpeta de APK.");
            QCOMPARE(principal->text(), "&Preparar");
        }
        {
            Ventana ventana(comando(), {}, false);
            auto *idioma = ventana.findChild<QComboBox *>("idioma");
            QCOMPARE(idioma->currentText(), "Español");
            QCOMPARE(ventana.findChild<QPushButton *>("principal")->text(), "&Preparar");
            idioma->setCurrentIndex(2);
        }
        {
            Ventana ventana(comando(), {}, true);
            auto *idioma = ventana.findChild<QComboBox *>("idioma");
            QCOMPARE(idioma->currentText(), "English");
            QCOMPARE(ventana.findChild<QPushButton *>("principal")->text(), "&Prepare");
            idioma->setCurrentIndex(0);
            QCOMPARE(idioma->currentText(), "Sistema");
            QCOMPARE(ventana.findChild<QPushButton *>("principal")->text(), "&Preparar");
        }
        Ventana ventana(comando(), {}, false);
        QCOMPARE(ventana.findChild<QComboBox *>("idioma")->currentText(), "System");
    }

    void recibirCarpeta(const QUrl &url)
    {
        carpetaRegistro = url;
    }

    void cierreJuego()
    {
        qputenv("PB3_PRUEBA_MODO", "cierre-juego");
        QFile pasos(home->filePath("pasos"));
        QVERIFY(pasos.open(QIODevice::WriteOnly));
        QCOMPARE(pasos.write("1234567"), 7);
        pasos.close();

        Ventana ventana(comando(), {}, true);
        ventana.show();
        ventana.arrancar();
        auto *principal = ventana.findChild<QPushButton *>("principal");
        QTRY_VERIFY(principal->isEnabled());
        QCOMPARE(principal->text(), "&Jugar");
        principal->click();
        auto *error = ventana.findChild<QLabel *>("error");
        auto *datos = ventana.findChild<QLabel *>("datosFallo");
        auto *detalles = ventana.findChild<QToolButton *>("detallesFallo");
        auto *abrirCarpeta = ventana.findChild<QPushButton *>("abrirCarpetaRegistro");
        QTRY_VERIFY(error->isVisible());
        QCOMPARE(error->text(), "El juego se cerró inesperadamente");
        QVERIFY(detalles->isVisible());
        QVERIFY(!datos->isVisible());
        QVERIFY(!abrirCarpeta->isVisible());
        detalles->click();
        QVERIFY(datos->isVisible());
        QCOMPARE(datos->text(), QString("Código de salida: -11\nRegistro: %1").arg(home->filePath("registro á.txt")));
        QVERIFY(abrirCarpeta->isVisible());

        ventana.findChild<QComboBox *>("idioma")->setCurrentIndex(2);
        QCOMPARE(error->text(), "The game closed unexpectedly");
        QCOMPARE(datos->text(), QString("Exit code: -11\nLog: %1").arg(home->filePath("registro á.txt")));
        QDesktopServices::setUrlHandler("file", this, "recibirCarpeta");
        abrirCarpeta->click();
        QCOMPARE(carpetaRegistro, QUrl::fromLocalFile(home->path()));
        detalles->click();
        QVERIFY(!datos->isVisible());
        QTRY_VERIFY(principal->isEnabled());
    }

    void contenidoCentrado()
    {
        Ventana ventana(comando(), {}, true);
        ventana.show();
        ventana.arrancar();
        QTRY_VERIFY(ventana.findChild<QPushButton *>("comprobar")->isEnabled());
        auto *panel = ventana.findChild<QWidget *>("panel");
        ventana.resize(1400, 700);
        QTRY_COMPARE(panel->width(), 760);
        QCOMPARE(panel->x(), (ventana.width() - panel->width()) / 2);
        for (int i : {1, 2}) {
            ventana.findChild<QComboBox *>("idioma")->setCurrentIndex(i);
            ventana.resize(420, 390);
            QTRY_COMPARE(ventana.width(), 420);
            QCOMPARE(panel->width(), 420 - 48);
            QCOMPARE(ventana.findChild<QScrollArea *>()->horizontalScrollBar()->maximum(), 0);
        }
    }

    void cancelarYReanudar_data()
    {
        QTest::addColumn<QString>("etapa");
        QTest::addColumn<qint64>("pasos");
        qint64 pasos = 0;
        for (const auto &id : {"verificar", "requisitos", "extraer", "generar", "compilar", "enlazar", "texturas"})
            QTest::newRow(id) << QString::fromLatin1(id) << pasos++;
    }

    void cancelarYReanudar()
    {
        QFETCH(QString, etapa);
        QFETCH(qint64, pasos);
        qputenv("PB3_PRUEBA_ETAPA", etapa.toUtf8());
        const auto ruta = home->filePath("Carpeta con acéntos");
        {
            Ventana ventana(comando(), ruta, true);
            ventana.show();
            ventana.arrancar();
            auto *principal = ventana.findChild<QPushButton *>("principal");
            auto *avance = ventana.findChild<QProgressBar *>("avance");
            QTRY_VERIFY(principal->isEnabled());
            QTest::keyClick(principal, Qt::Key_Space);
            QTRY_COMPARE(avance->value(), 40);
            QCOMPARE(ventana.findChild<QLabel *>("seleccion")->text(), ruta);
            QTest::keyClick(&ventana, Qt::Key_Escape);
            QTRY_COMPARE(principal->text(), "&Reanudar");
            QVERIFY(ventana.findChild<QLabel *>("aviso")->isVisible());

            QFile origen(home->filePath("ruta"));
            QVERIFY(origen.open(QIODevice::ReadOnly));
            QCOMPARE(QString::fromUtf8(origen.readAll()), ruta);
            QCOMPARE(QFileInfo(home->filePath("pasos")).size(), pasos);
        }

        qunsetenv("PB3_PRUEBA_ETAPA");
        Ventana ventana(comando(), {}, false);
        ventana.show();
        ventana.arrancar();
        auto *principal = ventana.findChild<QPushButton *>("principal");
        QTRY_VERIFY(principal->isEnabled());
        QCOMPARE(principal->text(), "&Resume");
        QTest::keyClick(principal, Qt::Key_Space);
        QTRY_COMPARE(principal->text(), "&Play");
        QTest::keyClick(principal, Qt::Key_Space);
        QTRY_VERIFY(QFile::exists(home->filePath("jugo")));
        QTRY_VERIFY(principal->isEnabled());
    }

    void errorConRegistro()
    {
        qputenv("PB3_PRUEBA_MODO", "error");
        Ventana ventana(comando(), home->filePath("inválido.apk"), false);
        ventana.show();
        ventana.arrancar();
        auto *principal = ventana.findChild<QPushButton *>("principal");
        QTRY_VERIFY(principal->isEnabled());
        principal->click();
        auto *error = ventana.findChild<QLabel *>("error");
        QTRY_VERIFY(error->isVisible());
        QCOMPARE(error->text(), "No hay espacio en disco.");
        ventana.findChild<QPushButton *>("registro")->click();
        auto *cuerpo = ventana.findChild<QPlainTextEdit *>();
        QVERIFY(cuerpo);
        QTRY_VERIFY(cuerpo->toPlainText().startsWith("Last 64 KiB"));
        QVERIFY(cuerpo->toPlainText().contains("Diagnóstico simulado con acentos"));
    }

    void mensajeIncompletoOCierre_data()
    {
        QTest::addColumn<QByteArray>("modo");
        QTest::addColumn<QString>("error");
        QTest::newRow("incompleto") << QByteArray("incompleto") << QString("invalid or incomplete");
        QTest::newRow("salida sin fin") << QByteArray("salida") << QString("exited unexpectedly");
    }

    void mensajeIncompletoOCierre()
    {
        QFETCH(QByteArray, modo);
        QFETCH(QString, error);
        qputenv("PB3_PRUEBA_MODO", modo);
        Ventana ventana(comando(), home->filePath("original.apk"), false);
        ventana.show();
        ventana.arrancar();
        auto *principal = ventana.findChild<QPushButton *>("principal");
        QTRY_VERIFY(principal->isEnabled());
        principal->click();
        auto *mensaje = ventana.findChild<QLabel *>("error");
        QTRY_VERIFY(mensaje->isVisible());
        QVERIFY(mensaje->text().contains(error));
        QVERIFY(principal->isEnabled());
    }

    void cerrarMientrasJuega()
    {
        qputenv("PB3_PRUEBA_MODO", "jugando");
        QFile pasos(home->filePath("pasos"));
        QVERIFY(pasos.open(QIODevice::WriteOnly));
        QCOMPARE(pasos.write("1234567"), 7);
        pasos.close();

        Ventana ventana(comando(), {}, false);
        ventana.show();
        ventana.arrancar();
        auto *principal = ventana.findChild<QPushButton *>("principal");
        QTRY_VERIFY(principal->isEnabled());
        principal->click();
        QTRY_VERIFY(QFile::exists(home->filePath("jugo")));
        QSignalSpy cerrada(&ventana, &Ventana::cerrada);
        QVERIFY(!ventana.close());
        QVERIFY(!ventana.isVisible());
        QCOMPARE(cerrada.size(), 0);
        QTRY_COMPARE(cerrada.size(), 1);
    }

    void selectorYTema()
    {
        const auto ruta = home->filePath("Selección con espacios.apk");
        QFile apk(ruta);
        QVERIFY(apk.open(QIODevice::WriteOnly));
        apk.close();
        Ventana ventana(comando(), {}, false);
        ventana.show();
        ventana.arrancar();
        QTRY_VERIFY(ventana.findChild<QPushButton *>("comprobar")->isEnabled());
        auto *tema = ventana.findChild<QComboBox *>("tema");
        tema->setCurrentIndex(1);
        QVERIFY(QApplication::palette().color(QPalette::Window).lightness() > 128);
        tema->setCurrentIndex(2);
        QVERIFY(QApplication::palette().color(QPalette::Window).lightness() < 128);
        tema->setCurrentIndex(0);

        const auto botones = ventana.findChildren<QPushButton *>();
        const auto archivo = std::find_if(botones.begin(), botones.end(), [](const QPushButton *boton) {
            return boton->text() == "Choose &file…";
        });
        QVERIFY(archivo != botones.end());
        (*archivo)->click();
        auto *dialogo = ventana.findChild<QFileDialog *>();
        QVERIFY(dialogo);
        dialogo->selectFile(ruta);
        QTRY_VERIFY(QMetaObject::invokeMethod(dialogo, "accept"));
        QTRY_COMPARE(ventana.findChild<QLabel *>("seleccion")->text(), ruta);
        QVERIFY(ventana.findChild<QPushButton *>("principal")->isEnabled());
    }

private:
    std::unique_ptr<QTemporaryDir> home;
    QUrl carpetaRegistro;
};

QTEST_MAIN(PruebaVentana)
#include "prueba_ventana.moc"
