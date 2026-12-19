#pragma once
#include "view.h"
struct LoginInfo {
    QString site, user, password;
    bool remember = false;
};
namespace Dialogs {
void info(QWidget *w, QString title, QString message, QStringList details = {});
bool login(QWidget *w, LoginInfo &data);
QString captcha(QWidget *w, QByteArray img);
QStringList numbers(QWidget *w);
bool edit(QWidget *w, Record &item, QStringList people, bool fresh);
bool assign(QWidget *w, int count, QStringList people, QString &electric, QString &mechanical);
bool preferences(QWidget *w, QString &dir, QString &user, QStringList &people, const QString &local);
bool columns(QWidget *w, QStringList &columns, const QList<Record> &items);
} // namespace Dialogs
