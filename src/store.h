#pragma once
#include "review.h"

enum class WriteMode { New, RefreshOA, EditGuide };
struct Snapshot {
    QList<Record> items;
    QStringList warnings;
};
struct Report {
    int saved = 0;
    QString lastId;
    QStringList issues;
};
// All disk operations for a workspace are serialized on one background thread.
class Store {
    struct CacheEntry {
        QDateTime time;
        qint64 size;
        Record item;
    };
    QHash<QString, CacheEntry> cache;
    Record readFile(const QString &path) const;

  public:
    Fields fields;
    explicit Store(const Fields &f) : fields(f) {}
    Snapshot scan(const QString &dir, bool force = false);
    Record save(const QString &dir, Record record, WriteMode mode, const QString &operatorName);
    Report importFile(QString path, QString dir, QString actor);
    int exportFile(QString path, const QList<Record> &records, bool training) const;
    static QString filename(QString id);
};
