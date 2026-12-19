#pragma once
#include <QtCore>

// The only persisted structure. Auth/session objects never enter a Record.
struct Record {
    QString id, requestId, customer, imported, fetched;
    QJsonObject demand, opinions;
    QString electric, mechanical, due, note;
    bool eDone = false, mDone = false;
    QString revision;
    QJsonArray history;
    QString state() const;
    bool overdue() const;
    bool fillVacancies(const QString &e, const QString &m);
    int pendingFor(const QString &person) const;
    bool mine(const QString &person) const;
    QString validate() const;
    QString field(const QString &label) const;
    QJsonObject json() const;
    static QStringList columns();
};

struct Fields {
    QJsonObject roles, options;
    QSet<QString> excluded, placeholders;
    bool load(const QString &path);
    Record parse(QJsonObject obj, QString requestId = {}, QString expected = {}) const;
    QJsonObject training(const Record &r) const;
    QJsonValue value(QJsonValue raw, QJsonObject meta, QString fid) const;
    bool valid(QJsonValue v) const;
};

QString plain(QJsonValue v);
QString joinValue(QJsonValue v);
QString first(QJsonObject obj, QStringList keys);
QString normalizeId(QString id);
bool numericId(const QString &s);
QString lookupId(QJsonValue response, QString mark);
QString clockNow();
QString localTime(QString iso);
QString personError(QString name);
