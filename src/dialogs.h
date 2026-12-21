#pragma once
#include "view.h"
#include "mailbox.h"
struct LoginInfo {
    QString site, user, password;
    bool remember = false, automatic = false;
};
namespace Dialogs {
void info(QWidget *w, QString title, QString message, QStringList details = {});
bool login(QWidget *w, LoginInfo &data);
bool reopen(QWidget *w, Record &record);
QString captcha(QWidget *w, QByteArray img);
QStringList numbers(QWidget *w);
bool edit(QWidget *w, Record &item, const Engineers &engineers, bool fresh);
bool assign(QWidget *w, int count, const Engineers &engineers, QString &electric, QString &mechanical,
            QString &due, WorkPlan &plan);
bool preferences(QWidget *w, QString &dir, const QString &user, const QString &local);
bool columns(QWidget *w, QStringList &columns, const QList<Record> &items, const QStringList &defaults,
             bool admin, bool production);
} // namespace Dialogs
