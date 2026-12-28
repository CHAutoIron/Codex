#pragma once
#include "workbook.h"
#include "access.h"
#include "mailbox.h"

enum class WriteMode {
    New,
    RefreshOA,
    EditGuide,
    SyncSheet,
    UpdateExisting,
    ReopenGuide,
    ReminderSent,
    IgnoreChange
};
struct Snapshot {
    QList<Record> items;
    bool administrator = false;
    QStringList warnings;
    QJsonArray tasks;
    Engineers engineers;
};
struct Report {
    int saved = 0, skipped = 0, updated = 0;
    QString lastId;
    QStringList issues;
};
// Workspace scans and writes are serialized. A cancelled scan retains its own Store until it exits.
class Store {
    Access access;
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
    void unlock(const QString &dir, const QString &password) {
        cache.clear();
        access.unlock(dir, password);
    }
    void lock() {
        cache.clear();
        access.lock();
    }
    bool isAdmin(const QString &dir) const {
        return access.current(dir);
    }
    void changePassword(const QString &dir, const QString &oldPassword, const QString &password) {
        access.changePassword(dir, oldPassword, password);
    }
    void saveNote(const QString &dir, const Record &record, const QString &text, const QString &actor);
    void saveEngineers(const QString &dir, const Engineers &previous, const Engineers &next);
    void saveTask(const QString &dir, QJsonObject task);
    void post(const QString &dir, const Letter &letter, const Engineers &expected, const QString &sender,
              const Record &task = {}) const;
    void checkRevision(const QString &dir, const Record &record) const;
    Snapshot scan(const QString &dir, bool force = false);
    Record save(const QString &dir, Record record, WriteMode mode, const QString &operatorName,
                const QString &productionId = {});
    Report importRows(const Workbook &book, const QString &dir, const QString &actor);
    Report importWorkbook(const QByteArray &data, Sheet source, QString dir, QString actor);
    Report importFile(QString path, QString dir, QString actor, Sheet source = Sheet::Auto);
    int exportFile(const QString &dir, QString path, const QList<Record> &records, bool training) const;
    static QString filename(QString id);
};
