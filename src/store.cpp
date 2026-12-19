#include "store.h"

namespace {
constexpr qint64 maxRecord = 8 * 1024 * 1024;
QByteArray readBytes(QString path, qint64 maxSize) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        throw QString("讀取失敗，%1").arg(f.errorString());
    auto bytes = f.read(maxSize + 1);
    if (bytes.size() > maxSize)
        throw QString("檔案超過 %1 MB，請拆分後再匯入。").arg(maxSize / 1024 / 1024);
    if (f.error() != QFileDevice::NoError)
        throw f.errorString();
    if (bytes.startsWith("\xEF\xBB\xBF"))
        bytes.remove(0, 3);
    return bytes;
}
void atomicWrite(QString path, const QByteArray &bytes) {
    QSaveFile f(path);
    f.setDirectWriteFallback(false);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
        throw QString("寫入失敗，請檢查共用目錄權限及連線。%1").arg(f.errorString());
}
QString showPerson(QString s) {
    return s.isEmpty() ? "未指派" : s;
}
} // namespace
QString Store::filename(QString id) {
    return "review-" +
           QString::fromLatin1(
               QCryptographicHash::hash(normalizeId(id).toUtf8(), QCryptographicHash::Sha256).toHex()) +
           ".json";
}
Record Store::readFile(const QString &path) const {
    auto obj = QJsonDocument::fromJson(readBytes(path, maxRecord)).object();
    if (obj["schema"].toInt() != 1 || obj["revision"].toString().isEmpty() ||
        obj["导入时间"].toString().isEmpty())
        throw QString("記錄毀損或版本不符，已略過。");
    auto r = fields.parse(obj);
    if (filename(r.id) != QFileInfo(path).fileName())
        throw QString("檔名與評審單號不符。");
    return r;
}
Snapshot Store::scan(const QString &dir, bool force) {
    QDir d(dir);
    if (dir.isEmpty() || !d.exists() || !d.isReadable())
        throw QString("無法存取工作區，請檢查網路連線或選擇其他資料夾。");
    Snapshot out;
    QHash<QString, CacheEntry> next;
    for (const auto &info :
         d.entryInfoList({"review-*.json"}, QDir::Files | QDir::NoSymLinks, QDir::Unsorted)) {
        QString path = info.absoluteFilePath();
        auto it = cache.constFind(path);
        try {
            if (!force && it != cache.constEnd() && it->size == info.size() && it->time == info.lastModified())
                next.insert(path, it.value());
            else
                next.insert(path, {info.lastModified(), info.size(), readFile(path)});
            out.items << next.value(path).item;
        } catch (const QString &e) {
            out.warnings << info.fileName() + "  " + e;
        }
    }
    if (!d.exists() || !d.isReadable())
        throw QString("工作區已中斷，保留上一次顯示的清單。");
    cache.swap(next);
    std::sort(out.items.begin(), out.items.end(), [](const Record &a, const Record &b) {
        return a.imported == b.imported ? a.id > b.id : a.imported > b.imported;
    });
    return out;
}
Record Store::save(const QString &dir, Record r, WriteMode mode, const QString &actor) {
    r.id = normalizeId(r.id);
    r.electric = r.electric.trimmed();
    r.mechanical = r.mechanical.trimmed();
    if (auto reason = r.validate(); !reason.isEmpty())
        throw reason;
    if (dir.isEmpty() || !QDir(dir).exists())
        throw QString("工作區無法使用，未寫入。");
    auto path = QDir(dir).filePath(filename(r.id));
    QLockFile lock(path + ".lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock(1800))
        throw QString("此單正由其他人儲存或目錄不可寫，請稍後重試。");
    QStringList changes;
    QString now = clockNow();
    if (QFileInfo(path).isSymLink())
        throw QString("記錄不允許使用符號連結。");
    if (QFileInfo::exists(path)) {
        if (mode == WriteMode::New)
            throw QString("已有同單號記錄，未覆蓋。需要同步時請選取該列並更新 OA。");
        auto disk = readFile(path);
        if (mode == WriteMode::EditGuide) {
            if (disk.revision != r.revision)
                throw QString("其他人已修改此單，未覆蓋新版本。請重新讀取後再編輯。");
            if (disk.electric != r.electric)
                changes << "電氣 " + showPerson(disk.electric) + " → " + showPerson(r.electric);
            if (disk.mechanical != r.mechanical)
                changes << "結構 " + showPerson(disk.mechanical) + " → " + showPerson(r.mechanical);
            if (disk.eDone != r.eDone)
                changes << (r.eDone ? "電氣已完成" : "電氣待完成");
            if (disk.mDone != r.mDone)
                changes << (r.mDone ? "結構已完成" : "結構待完成");
            if (disk.due != r.due)
                changes << (r.due.isEmpty() ? QString("清除期限") : "期限 " + r.due);
            if (disk.note != r.note)
                changes << "修改備註";
            disk.electric = r.electric;
            disk.mechanical = r.mechanical;
            disk.note = r.note;
            disk.due = r.due;
            disk.eDone = r.eDone;
            disk.mDone = r.mDone;
        } else {
            if (!disk.requestId.isEmpty() && disk.requestId != r.requestId)
                throw QString("流程 ID 與現有記錄不符，已保留原檔。");
            disk.demand = r.demand;
            disk.opinions = r.opinions;
            disk.requestId = r.requestId;
            disk.fetched = now;
            if (!r.customer.isEmpty())
                disk.customer = r.customer;
            changes << "同步 OA 需求與意見";
        }
        if (changes.isEmpty())
            return disk;
        r = disk;
    } else {
        if (mode == WriteMode::EditGuide)
            throw QString("原記錄已移除，請重新整理。");
        if (r.imported.isEmpty())
            r.imported = now;
        changes << "建立評審";
        if (!r.electric.isEmpty())
            changes << "電氣 " + r.electric;
        if (!r.mechanical.isEmpty())
            changes << "結構 " + r.mechanical;
    }
    r.revision = QUuid::createUuid().toString(QUuid::WithoutBraces);
    r.history.append(QJsonObject{{"at", now}, {"by", actor}, {"action", changes.join(" · ")}});
    auto bytes = QJsonDocument(r.json()).toJson(QJsonDocument::Compact);
    if (bytes.size() > maxRecord)
        throw QString("單筆超過 8 MB，未寫入。");
    atomicWrite(path, bytes);
    cache.remove(path);
    return r;
}
Report Store::importFile(QString path, QString dir, QString actor) {
    auto data = readBytes(path, 64 * 1024 * 1024);
    Report out;
    auto importOne = [&](QJsonValue value, int i) {
        try {
            auto r = fields.parse(value.toObject());
            save(dir, r, WriteMode::New, actor);
            out.saved++;
            out.lastId = r.id;
        } catch (const QString &e) {
            out.issues << QString("第 %1 筆  %2").arg(i).arg(e);
        }
    };
    if (path.endsWith(".jsonl", Qt::CaseInsensitive)) {
        int i = 0;
        for (auto &line : data.split('\n')) {
            ++i;
            if (!line.trimmed().isEmpty())
                importOne(QJsonDocument::fromJson(line).object(), i);
        }
    } else {
        QJsonParseError error;
        auto doc = QJsonDocument::fromJson(data, &error);
        if (doc.isNull())
            throw QString("JSON 格式錯誤，位置 %1").arg(error.offset);
        if (doc.isObject())
            importOne(doc.object(), 1);
        else {
            int i = 0;
            for (auto x : doc.array())
                importOne(x, ++i);
        }
    }
    return out;
}
int Store::exportFile(QString path, const QList<Record> &records, bool training) const {
    if (QFileInfo(path).fileName().startsWith("review-", Qt::CaseInsensitive) &&
        QFileInfo(path).fileName().size() == 76)
        throw QString("請勿覆蓋工作區記錄，請另取檔名。");
    QJsonArray all;
    QByteArray lines;
    for (auto &r : records) {
        if (!training) {
            all.append(r.json());
            continue;
        }
        auto sample = fields.training(r);
        if (!sample.isEmpty()) {
            all.append(sample);
            lines += QJsonDocument(sample).toJson(QJsonDocument::Compact) + '\n';
        }
    }
    if (all.isEmpty())
        throw QString("沒有符合條件的資料，訓練樣本需同時包含需求及有效意見。");
    atomicWrite(path, training ? lines : QJsonDocument(all).toJson(QJsonDocument::Indented));
    return int(all.size());
}
