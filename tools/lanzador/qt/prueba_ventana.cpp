#include "ventana.hpp"

#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTemporaryDir>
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
        qunsetenv("PB3_PRUEBA_MODO");
        qunsetenv("PB3_PRUEBA_ETAPA");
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
};

QTEST_MAIN(PruebaVentana)
#include "prueba_ventana.moc"
