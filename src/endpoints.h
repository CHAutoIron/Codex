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
QString requestId(QString input);
} // namespace Endpoints
