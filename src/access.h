#pragma once
#include <QtCore>

// An unlocked session belongs to one workspace. Only the wrapped data key is stored.
class Access {
    QString root;
    QByteArray key, envelope;

  public:
    Access() = default;
    Q_DISABLE_COPY(Access)
    ~Access() {
        lock();
    }
    bool active() const {
        return !key.isEmpty();
    }
    bool current(const QString &dir) const;
    void unlock(const QString &dir, const QString &password);
    void changePassword(const QString &dir, const QString &oldPassword, const QString &password);
    void lock();
    void require(const QString &dir) const;
    QJsonObject protect(QJsonObject record) const;
    QJsonObject open(QJsonObject record) const;
    static bool financial(QString field);
    static QString fileName() {
        return "aioa-access.json";
    }
};
