#include "ventana.hpp"
#include "configuracion.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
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
        QCOMPARE(impedimento->text(), "Procesador no compatible.");
        QVERIFY(ventana.findChild<QLabel *>("cpu")->text().startsWith("No compatible · "));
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
        auto *cambiarApk = ventana.findChild<QToolButton *>("cambiarApk");
        QVERIFY(cambiarApk && cambiarApk->isVisible());
        QCOMPARE(cambiarApk->text(), "Cambiar APK…");
        QCOMPARE(cambiarApk->menu()->actions().size(), 2);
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
        QVERIFY(!ventana.findChild<QPushButton *>("abrirConfiguracion")->isEnabled());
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

    void configuracion()
    {
        Ventana ventana(comando(), {}, true);
        ventana.show();
        ventana.findChild<QPushButton *>("abrirConfiguracion")->click();
        auto *dialogo = ventana.findChild<Configuracion *>();
        QVERIFY(dialogo);
        auto *guardar = dialogo->findChild<QPushButton *>("guardarConfig");
        auto *tabs = dialogo->findChild<QTabWidget *>("pestanasConfig");
        QTRY_COMPARE(tabs->count(), 8);
        QVERIFY(!guardar->isEnabled());
        auto *ancho = dialogo->findChild<QSpinBox *>("ventana.ancho");
        QVERIFY(ancho);
        ancho->setValue(1500);
        dialogo->findChild<QPushButton *>("ventana.ancho.restablecer")->click();
        QCOMPARE(ancho->value(), 1280);
        QVERIFY(!guardar->isEnabled());
        auto *modo = dialogo->findChild<QComboBox *>("ventana.modo");
        modo->setCurrentIndex(modo->findData("sin_bordes"));
        QVERIFY(!ancho->isEnabled());
        QVERIFY(!dialogo->findChild<QSpinBox *>("ventana.alto")->isEnabled());
        QCOMPARE(dialogo->findChild<QLabel *>("ventana.ancho.aviso")->text(), "Sin bordes usa el tamaño del monitor.");
        modo->setCurrentIndex(modo->findData("ventana"));
        QVERIFY(ancho->isEnabled());
        auto *render = dialogo->findChild<QComboBox *>("ventana.resolucion_render");
        auto *activa = dialogo->findChild<QLabel *>("renderActiva");
        QVERIFY(render && activa);
        QCOMPARE(render->currentData().toString(), "1080p");
        QCOMPARE(activa->text(), "Resolución al iniciar · Automática");
        auto *escala = dialogo->findChild<QDoubleSpinBox *>("ventana.escala_render");
        QVERIFY(!escala->isEnabled());
        QCOMPARE(escala->decimals(), 2);
        QCOMPARE(escala->value(), 1.23);
        render->setCurrentIndex(render->findData("personalizada"));
        QVERIFY(escala->isEnabled());
        auto *activarRender = dialogo->findChild<QCheckBox *>("ventana.render_configurada");
        activarRender->setChecked(true);
        QCOMPARE(activa->text(), "Resolución al iniciar · personalizada");
        activarRender->setChecked(false);
        render->setCurrentIndex(render->findData("720p"));
        QCOMPARE(activa->text(), "Resolución al iniciar · Automática");
        auto *gpu = dialogo->findChild<QComboBox *>("gpu.dispositivo");
        QCOMPARE(gpu->currentData().toString(), "GPU anterior");
        QCOMPARE(gpu->currentText(), "GPU anterior (valor guardado)");
        QVERIFY(gpu->findData("GPU detectada") >= 0);
        QCOMPARE(dialogo->findChild<QComboBox *>("juego.idioma")->currentText(), "xx_YY (valor guardado)");

        auto *nueva = dialogo->findChild<QCheckBox *>("interfaz.opcion_nueva");
        QVERIFY(nueva);
        tabs->setCurrentIndex(7);
        nueva->setChecked(true);

        tabs->setCurrentIndex(5);
        auto *especial = dialogo->findChild<QPushButton *>("teclas.a_pie.especial");
        auto *aviso = dialogo->findChild<QLabel *>("teclas.a_pie.especial.aviso");
        QVERIFY(especial && aviso);
        QCOMPARE(especial->accessibleName(), "Segundo botón");
        asignar(especial, Qt::Key_S);
        QCOMPARE(especial->text(), "S");
        QVERIFY(aviso->text().isEmpty());   // S se usa solo en otro contexto.
        asignar(especial, Qt::Key_W);
        QCOMPARE(especial->text(), "W");
        QVERIFY(aviso->isVisible());
        QVERIFY(aviso->text().contains("Adelante"));

        auto *disparar = dialogo->findChild<QPushButton *>("teclas.a_pie.disparar");
        QCOMPARE(disparar->text(), "Clic izquierdo · Espacio");
        QTimer::singleShot(0, disparar, [] {
            auto *editor = QApplication::activeModalWidget();
            auto *asignaciones = editor->findChild<QListWidget *>("asignaciones");
            const auto capturar = [editor](const char *boton, bool cancelar) {
                QTimer::singleShot(0, editor, [cancelar] {
                    auto *captura = QApplication::activeModalWidget();
                    if (cancelar)
                        captura->findChild<QPushButton *>("cancelarCaptura")->click();
                    else
                        QTest::keyClick(captura->findChild<QLabel *>("capturaTecla"), Qt::Key_Escape);
                });
                editor->findChild<QPushButton *>(boton)->click();
            };
            capturar("cambiarAsignacion", true);
            QCOMPARE(asignaciones->item(0)->text(), "Clic izquierdo");
            capturar("anadirAsignacion", false);
            QCOMPARE(asignaciones->count(), 3);
            QCOMPARE(asignaciones->item(2)->text(), "Escape");
            asignaciones->setCurrentRow(1);
            editor->findChild<QPushButton *>("quitarAsignacion")->click();
            editor->findChild<QPushButton *>("aceptarAsignaciones")->click();
        });
        disparar->click();
        QCOMPARE(disparar->text(), "Clic izquierdo · Escape");
        QCOMPARE(dialogo->findChild<QPushButton *>("mando.a_pie.adelante")->text(), "Stick izquierdo arriba · RB");
        QTimer::singleShot(0, dialogo, [] {
            if (auto *pregunta = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                pregunta->button(QMessageBox::No)->click();
        });
        QVERIFY(!dialogo->close());
        QVERIFY(dialogo->isVisible());

        qputenv("PB3_PRUEBA_MODO", "conflicto");
        guardar->click();
        QTRY_VERIFY(guardar->isEnabled());
        QVERIFY(dialogo->findChild<QLabel *>("estadoConfig")->text().contains("cambió fuera"));
        QCOMPARE(especial->text(), "W");
        qunsetenv("PB3_PRUEBA_MODO");
        guardar->click();
        QTRY_COMPARE(dialogo->findChild<QLabel *>("estadoConfig")->text(), "Configuración guardada.");
        QVERIFY(!guardar->isEnabled());
        QFile peticion(home->filePath("cambios"));
        QVERIFY(peticion.open(QIODevice::ReadOnly));
        const auto cambios = QJsonDocument::fromJson(peticion.readAll()).object();
        QCOMPARE(cambios.size(), 4);
        QCOMPARE(cambios.value("ventana.resolucion_render").toString(), "720p");
        QCOMPARE(dialogo->findChild<QLabel *>("renderActiva")->text(),
                 "Resolución al iniciar · Automática");
        QCOMPARE(cambios.value("interfaz.opcion_nueva"), QJsonValue(true));
        QCOMPARE(cambios.value("teclas.a_pie.especial"), QJsonValue(QJsonArray{"W"}));
        QCOMPARE(cambios.value("teclas.a_pie.disparar"), QJsonValue(QJsonArray{"Mouse Left", "Escape"}));
    }

    void configuracionMotorReal()
    {
        const auto motor = qEnvironmentVariable("PB3_PRUEBA_CONFIG_MOTOR");
        if (motor.isEmpty())
            QSKIP("Motor real opcional; requiere el port empaquetado.");
        const QDir config(home->filePath("config"));
        QVERIFY(config.mkpath("payback3"));
        for (const auto &nombre : {"CONFIG", "DATA", "CACHE", "STATE"})
            qputenv(QByteArray("XDG_") + nombre + "_HOME", home->filePath(QByteArray(nombre).toLower()).toUtf8());
        const auto ruta = config.filePath("payback3/port.toml");
        QVERIFY(QFile::copy(qEnvironmentVariable("PB3_PRUEBA_PORT_TOML"), ruta));

        Ventana ventana({motor, {}}, {}, true);
        ventana.show();
        ventana.findChild<QComboBox *>("tema")->setCurrentIndex(1);
        ventana.findChild<QPushButton *>("abrirConfiguracion")->click();
        auto *dialogo = ventana.findChild<Configuracion *>();
        QVERIFY(dialogo);
        auto *guardar = dialogo->findChild<QPushButton *>("guardarConfig");
        QTRY_VERIFY(dialogo->findChild<QComboBox *>("ventana.resolucion_render"));
        QVERIFY(!guardar->isEnabled());
        QFile original(qEnvironmentVariable("PB3_PRUEBA_PORT_TOML")), copia(ruta);
        QVERIFY(original.open(QIODevice::ReadOnly));
        QVERIFY(copia.open(QIODevice::ReadOnly));
        QCOMPARE(copia.readAll(), original.readAll());
        copia.close();
        QVERIFY(!QFile::exists(ruta + ".bak"));

        const auto rutaCapturas = qEnvironmentVariable("PB3_PRUEBA_CAPTURAS");
        auto *tabs = dialogo->findChild<QTabWidget *>("pestanasConfig");
        const QStringList titulos{"ventana", "juego", "gpu", "audio", "raton", "teclado", "mando", "interfaz"};
        if (!rutaCapturas.isEmpty()) {
            dialogo->resize(840, 760);
            for (int i = 0; i < tabs->count(); i++) {
                tabs->setCurrentIndex(i);
                QApplication::processEvents();
                QVERIFY(dialogo->grab().save(QDir(rutaCapturas).filePath(titulos[i] + ".png")));
            }
        }

        tabs->setCurrentIndex(0);
        auto *render = dialogo->findChild<QComboBox *>("ventana.resolucion_render");
        QCOMPARE(render->count(), 10);
        render->setCurrentIndex(render->findData("540p"));
        dialogo->findChild<QComboBox *>("ventana.modo")->setCurrentIndex(
            dialogo->findChild<QComboBox *>("ventana.modo")->findData("ventana"));
        dialogo->findChild<QSpinBox *>("ventana.ancho")->setValue(1040);
        tabs->setCurrentIndex(4);
        auto *raton = dialogo->findChild<QCheckBox *>("raton.invertir_y");
        raton->setChecked(!raton->isChecked());
        tabs->setCurrentIndex(5);
        asignar(dialogo->findChild<QPushButton *>("teclas.a_pie.especial"), Qt::Key_J);
        guardar->click();
        QTRY_COMPARE(dialogo->findChild<QLabel *>("estadoConfig")->text(), "Configuración guardada.");
        QVERIFY(!guardar->isEnabled());
        QFile respaldo(ruta + ".bak");
        QVERIFY(respaldo.open(QIODevice::ReadOnly));
        QVERIFY(original.seek(0));
        QCOMPARE(respaldo.readAll(), original.readAll());
        const auto salida = qEnvironmentVariable("PB3_PRUEBA_CONFIG_GUARDADA");
        if (!salida.isEmpty())
            QVERIFY(QFile::copy(ruta, salida));
    }

private:
    void asignar(QPushButton *especial, Qt::Key tecla)
    {
        QTimer::singleShot(0, especial, [tecla] {
            auto *dialogo = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            auto *editar = dialogo ? dialogo->findChild<QPushButton *>("cambiarAsignacion") : nullptr;
            if (!editar) {
                if (dialogo) dialogo->reject();
                QFAIL("Falta el selector de asignaciones.");
            }
            QTimer::singleShot(0, dialogo, [tecla] {
                auto *captura = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                auto *area = captura ? captura->findChild<QLabel *>("capturaTecla") : nullptr;
                if (!area) {
                    if (captura) captura->reject();
                    QFAIL("Falta la captura de teclas.");
                }
                QTest::keyClick(area, tecla);
                if (captura->isVisible()) captura->reject();
            });
            editar->click();
            dialogo->findChild<QPushButton *>("aceptarAsignaciones")->click();
        });
        especial->click();
    }

    std::unique_ptr<QTemporaryDir> home;
    QUrl carpetaRegistro;
};

QTEST_MAIN(PruebaVentana)
#include "prueba_ventana.moc"
