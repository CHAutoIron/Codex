#pragma once
#include "review.h"

struct Letter {
    QString title, body, review;
    QStringList recipients;
    QString id, at, sender;
    bool read = false;
};

// One immutable message per send. Only the recipient's read list is mutable.
// Only one background read uses a cache at a time.
class Mailbox {
    QString folder;
    QHash<QString, QJsonObject> cache;

  public:
    QList<Letter> receive(const QString &dir, const QString &userId, const QString &owner, bool force = false);
    static void markRead(const QString &dir, const QString &userId, const QStringList &ids);
};
