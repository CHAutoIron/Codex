#pragma once
#include <QtCore>
namespace Update {
QString channel();
bool allowed(QString path);
QString latest(QString root, QString current, QString cache);
void fetch(QString workspace, QString cache, QString current);
} // namespace Update
