#include "mailbox.h"
#include "store.h"

namespace {
QDir folderFor(const QString &path, bool create = false) {
    QDir base(path);
    if (path.isEmpty() || !base.exists() || !base.isReadable())
        throw QString("无法访问消息工作区，请检查共享目录连接。");
    const auto dir = base.filePath("messages");
    if (create && !base.mkpath("messages"))
        throw QString("无法创建消息目录，请检查共享目录权限。");
    QFileInfo info(dir);
    if (info.isSymLink() || (info.exists() && (!info.isDir() || !info.isReadable())))
        throw QString("消息目录不可读取或为符号链接。");
    return QDir(dir);
}
QString receipts(const QDir &box, const QString &userId) {
    if (!numericId(userId))
        throw QString("请先登录 OA 确认收件人身份。");
    return box.filePath("read-" + userId + ".json");
}
QJsonObject load(const QString &path) {
    QFile f(path);
    if (QFileInfo(path).isSymLink() || !f.open(QIODevice::ReadOnly) || f.size() > 8 * 1024 * 1024)
        throw QString("无法读取消息文件。");
    auto doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject() || f.error() != QFileDevice::NoError)
        throw QString("消息文件格式不正确。");
    return doc.object();
}
void write(const QString &path, const QJsonObject &obj) {
    QSaveFile f(path);
    f.setDirectWriteFallback(false);
    const auto data = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if (data.size() > 8 * 1024 * 1024 || QFileInfo(path).isSymLink() || !f.open(QIODevice::WriteOnly) ||
        f.write(data) != data.size() || !f.commit())
        throw QString("未能保存消息，请检查共享目录连接和写入权限。");
}
} // namespace
void Store::post(const QString &dir, const Letter &letter, const Engineers &expected, const QString &sender,
                 const Record &task) const {
    access.require(dir);
    if (letter.title.trimmed().isEmpty() || letter.title.size() > 120 || letter.body.trimmed().isEmpty() ||
        letter.body.size() > 4000 || letter.recipients.isEmpty())
        throw QString("请填写标题、消息内容并选择收件人。");
    const auto roster = QDir(dir).filePath("engineers.json");
    if ((QFileInfo::exists(roster) ? load(roster) : QJsonObject{}) != expected.entries)
        throw QString("人员名单已改变，请刷新后重新选择。");
    QMap<QString, QString> staff;
    for (auto it = expected.entries.begin(); it != expected.entries.end(); ++it)
        staff[it.value().toObject()["owner"].toString()] = Engineers::localId(it.key()) ? QString() : it.key();
    QJsonArray to;
    for (const auto &person : letter.recipients) {
        const auto id = staff.value(person);
        if (person.trimmed().isEmpty() || !personError(person).isEmpty() || (!id.isEmpty() && !numericId(id)))
            throw QString("收件人无效，请检查人员名单。");
        if (!id.isEmpty()) {
            to.append("id:" + id);
        } else {
            for (auto it = expected.entries.begin(); it != expected.entries.end(); ++it)
                if (!Engineers::localId(it.key()) && it.value().toObject()["name"].toString() == person)
                    throw QString("收件人重名，请在分工中指定具体人员。");
            to.append("name:" + person);
        }
    }
    const auto box = folderFor(dir, true);
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!task.id.isEmpty())
        checkRevision(dir, task);
    write(box.filePath("msg-" + id + ".json"), {{"id", id},
                                                {"at", clockNow()},
                                                {"sender", sender.isEmpty() ? "管理员" : sender},
                                                {"title", letter.title.trimmed()},
                                                {"body", letter.body.trimmed()},
                                                {"review", task.id},
                                                {"to", to}});
}

QList<Letter> Mailbox::receive(const QString &dir, const QString &userId, const QString &owner, bool force) {
    const auto box = folderFor(dir);
    const auto path = receipts(box, userId);
    if (force || folder != box.absolutePath()) {
        folder = box.absolutePath();
        cache.clear();
    }
    if (!box.exists()) {
        cache.clear();
        return {};
    }
    const auto seen = QFileInfo::exists(path) ? load(path) : QJsonObject{};
    QList<Letter> result;
    QHash<QString, QJsonObject> next;
    for (const auto &name : box.entryList({"msg-*.json"}, QDir::Files | QDir::NoSymLinks, QDir::Unsorted)) {
        if (QThread::currentThread()->isInterruptionRequested())
            return {};
        QJsonObject obj = cache.value(name);
        if (obj.isEmpty()) {
            try {
                obj = load(box.filePath(name));
            } catch (const QString &) {
                continue;
            } // Retry unreadable files at the next poll.
        }
        const auto id = obj.value("id").toString();
        if (QUuid(id).isNull() || name != "msg-" + id + ".json")
            continue;
        next.insert(name, obj);
        const auto to = obj.value("to").toArray();
        if (!to.contains("id:" + userId) && (owner.isEmpty() || !to.contains("name:" + owner)))
            continue;
        Letter letter;
        letter.id = id;
        letter.title = obj.value("title").toString();
        letter.body = obj.value("body").toString();
        letter.review = obj.value("review").toString();
        letter.at = obj.value("at").toString();
        letter.sender = obj.value("sender").toString();
        letter.read = seen.contains(id);
        result << letter;
    }
    if (!box.exists() || !box.isReadable())
        throw QString("消息目录暂时不可用。");
    cache.swap(next);
    std::sort(result.begin(), result.end(), [](const Letter &a, const Letter &b) {
        if (a.read != b.read)
            return !a.read;
        return a.at > b.at;
    });
    return result;
}
void Mailbox::markRead(const QString &dir, const QString &userId, const QStringList &ids) {
    const auto box = folderFor(dir);
    auto path = receipts(box, userId);
    QLockFile lock(path + ".lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock(1500))
        throw QString("已读状态正在更新，请稍后重试。");
    auto seen = QFileInfo::exists(path) ? load(path) : QJsonObject{};
    for (const auto &id : ids) {
        if (QUuid(id).isNull())
            throw QString("消息编号无效。");
        seen.insert(id, true);
    }
    write(path, seen);
}
