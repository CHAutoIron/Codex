#pragma once
#include <QtCore>

namespace Endpoints {
struct Route {
    QString key, title, path;
};
const QList<Route> &routes();
QString path(QString key);
bool validPath(QString path);
QString site();
QString defaultWorkspace();
QString defaultAddress(QString key);
QString address(QString key);
bool setAddress(QString key, QString url);
QString requestId(QString input);
} // namespace Endpoints
