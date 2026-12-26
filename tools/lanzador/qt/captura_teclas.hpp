#pragma once

#include <QStringList>

class QWidget;

QString capturarTecla(QWidget *padre, bool espanol, const QStringList &scancodes, const QStringList &raton);
QString nombreAsignacion(const QString &id, bool mando, bool espanol);
