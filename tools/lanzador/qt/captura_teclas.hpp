#pragma once

#include <QStringList>

class QWidget;

QString capturarTecla(QWidget *padre, bool espanol, const QStringList &scancodes, const QStringList &raton);
