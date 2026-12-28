#pragma once
#include <QtCore>

enum class ReviewType { All, New, Upgrade, Production, Other, Changed };
bool batchReview(const QString &id);
ReviewType reviewType(const QString &id);

// Signed download URLs and session data never enter a Record.
struct Attachment {
    QString name, size, imageId, field;
    static QList<Attachment> fromForm(QJsonObject obj);
    static QString downloadLink(QJsonObject obj, const Attachment &file);
};

struct Engineers {
    QJsonObject entries; // OA 编号或未绑定编号的本地标识 → 姓名及专业
    static bool localId(const QString &id);
    void addManual(QString name, QString role, QString id = {});
    Engineers withDepartment(const QMap<QString, QString> &people) const;
    QStringList names(QString role = {}) const;
    QString owner(QString login, const QString &id) const;
};

struct WorkPlan {
    QString start;
    double electricHours = 0, mechanicalHours = 0, guideHours = 0;
    double estimate() const {
        return guideHours > 0 ? guideHours : electricHours + mechanicalHours;
    }
};

struct Record {
    QString id, requestId, customer, imported, fetched;
    QJsonObject demand, opinions, order;
    QList<Attachment> attachments;
    QString electric, mechanical, due, note, kind;
    bool manualDue = false, manualElectric = false, manualMechanical = false;
    bool initialChanged = false, commentChanged = false, reopened = false;
    QString previousInitial, previousComment;
    // Presence of a key also represents a change from a previously blank opinion.
    QJsonObject previousRoles;
    static const QStringList &trackedRoles();
    bool hasChanges() const {
        return initialChanged || commentChanged || !previousRoles.isEmpty();
    }
    QString changeTitle() const;
    QString revisionComment() const;
    QString initialOpinion() const;
    QString businessManager() const {
        return order.value("业务经理").toString().trimmed();
    }
    ReviewType category() const {
        return reopened && reviewType(id) != ReviewType::Production ? ReviewType::New : reviewType(id);
    }
    bool statusApplied = false, awaitingDispatch = false;
    bool assignedTo(const QString &person) const;
    // Production rows keep their own stable storage key even when they share a review.
    QString reviewNumber() const;
    QString requirement() const;
    static QStringList productionFields();
    static QStringList productionDefaults();
    bool eDone = false, mDone = false;
    WorkPlan plan;
    QString electricFinished, mechanicalFinished;
    bool fromOrders = false;
    QString revision;
    QJsonArray history;
    QString state() const;
    bool overdue() const;
    bool fillVacancies(const QString &e, const QString &m, const QString &deadline = {},
                       const WorkPlan &schedule = {});
    int pendingFor(const QString &person) const;
    bool mine(const QString &person) const;
    QString validate() const;
    QString field(const QString &label) const;
    QJsonObject json() const;
    static bool supportsSchema(QJsonValue schema) {
        return schema.toInt() == 1 || schema.toInt() == 2 || schema.toInt() == 3;
    }
    static QStringList columns();
};

struct Fields {
    QJsonObject roles, options, upgradeFields, upgradeRoles;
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
QStringList ownersOf(QString names);
