#pragma once
#include <QtCore>
namespace Security {
QString encrypt(const QString &value, const QJsonObject &key);
bool save(const QString &origin, const QString &user, const QString &password);
QString read(const QString &origin, const QString &user);
bool forget(const QString &origin, const QString &user);
} // namespace Security
