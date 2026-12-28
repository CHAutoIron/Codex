#include "store.h"

namespace {
constexpr qint64 maxRecord = 8 * 1024 * 1024;
QByteArray readBytes(QString path, qint64 maxSize) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        throw QString("读取失败，%1").arg(f.errorString());
    auto bytes = f.read(maxSize + 1);
    if (bytes.size() > maxSize)
        throw QString("文件超过 %1 MB，请拆分后再导入。").arg(maxSize / 1024 / 1024);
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
        throw QString("写入失败，请检查共享目录权限及连接。%1").arg(f.errorString());
}
QJsonArray readTasks(const QString &dir) {
    QFileInfo file(QDir(dir).filePath("work-items.json"));
    if (file.isSymLink())
        throw QString("任务文件不能使用符号链接。");
    if (!file.exists())
        return {};
    const auto doc = QJsonDocument::fromJson(readBytes(file.filePath(), maxRecord));
    if (!doc.isArray())
        throw QString("售后与优化任务文件损坏，请检查 work-items.json。");
    return doc.array();
}
QString rosterPath(const QString &dir) {
    return QDir(dir).filePath("engineers.json");
}
Engineers readEngineers(const QString &dir) {
    QFileInfo file(rosterPath(dir));
    if (file.isSymLink())
        throw QString("工程师名单不能使用符号链接。");
    if (!file.exists())
        return {};
    auto data = QJsonDocument::fromJson(readBytes(file.filePath(), maxRecord));
    if (!data.isObject())
        throw QString("工程师名单损坏，请检查 engineers.json。");
    return {data.object()};
}
bool syncProgress(Record &record, QString status) {
    status = status.trimmed();
    if (status.isEmpty() || (record.statusApplied && record.order.value("订单状态") == status))
        return false;
    record.statusApplied = true;
    record.awaitingDispatch = status == "指南";
    record.eDone = record.mDone = !record.awaitingDispatch;
    if (record.awaitingDispatch) {
        record.electricFinished.clear();
        record.mechanicalFinished.clear();
    }
    return true;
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
    if (!Record::supportsSchema(obj.value("schema")) || obj["revision"].toString().isEmpty() ||
        obj["导入时间"].toString().isEmpty())
        throw QString("记录毁损或版本不符，已跳过。");
    auto r = fields.parse(access.open(obj));
    if (filename(r.id) != QFileInfo(path).fileName())
        throw QString("文件名与评审单号不符。");
    return r;
}
Snapshot Store::scan(const QString &dir, bool force) {
    if (access.active() && !access.current(dir))
        lock();
    QDir d(dir);
    if (dir.isEmpty() || !d.exists() || !d.isReadable())
        throw QString("无法访问工作区，请检查网络连接或选择其他文件夹。");
    Snapshot out;
    out.administrator = access.active();
    try {
        out.engineers = readEngineers(dir);
    } catch (const QString &e) {
        out.warnings << e;
    }
    try {
        out.tasks = readTasks(dir);
    } catch (const QString &e) {
        out.warnings << e;
    }
    QHash<QString, CacheEntry> next;
    for (const auto &info :
         d.entryInfoList({"review-*.json"}, QDir::Files | QDir::NoSymLinks, QDir::Unsorted)) {
        if (QThread::currentThread()->isInterruptionRequested())
            return {};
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
        throw QString("工作区已中断，保留上一次显示的列表。");
    cache.swap(next);
    std::sort(out.items.begin(), out.items.end(), [](const Record &a, const Record &b) {
        return a.imported == b.imported ? a.id > b.id : a.imported > b.imported;
    });
    return out;
}
Record Store::save(const QString &dir, Record r, WriteMode mode, const QString &actor,
                   const QString &productionId) {
    access.require(dir);
    r.id = normalizeId(r.id);
    r.electric = r.electric.trimmed();
    r.mechanical = r.mechanical.trimmed();
    if (auto reason = r.validate(); !reason.isEmpty())
        throw reason;
    if (dir.isEmpty() || !QDir(dir).exists())
        throw QString("工作区无法使用，未写入。");
    if (!productionId.isEmpty() &&
        (mode != WriteMode::UpdateExisting || reviewType(productionId) != ReviewType::Production))
        throw QString("无效的生产问题关联。");
    auto path = QDir(dir).filePath(filename(productionId.isEmpty() ? r.id : productionId));
    QLockFile lock(path + ".lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock(1800))
        throw QString("此单正由其他人保存或目录不可写，请稍后重试。");
    QStringList changes;
    QString now = clockNow();
    if (QFileInfo(path).isSymLink())
        throw QString("记录不允许使用符号链接。");
    if (QFileInfo::exists(path)) {
        if (mode == WriteMode::New)
            throw QString("已有同单号记录，未覆盖。需要同步时请点击更新评审。");
        auto disk = readFile(path);
        if (mode == WriteMode::ReopenGuide || mode == WriteMode::ReminderSent ||
            mode == WriteMode::IgnoreChange) {
            if (disk.revision != r.revision || !disk.hasChanges())
                throw QString("评审变更已处理或记录有更新，请刷新后核对。");
            if (mode == WriteMode::ReopenGuide) {
                auto due = QDate::fromString(r.due, Qt::ISODate);
                if (!due.isValid() || due < QDate::currentDate())
                    throw QString("请指定今天或以后的截止日期。");
                disk.awaitingDispatch = false;
                disk.reopened = true;
                disk.eDone = disk.mDone = false;
                disk.electricFinished.clear();
                disk.mechanicalFinished.clear();
                disk.plan = {};
                disk.due = r.due;
                disk.manualDue = true;
                changes << "指南已下，转入指南编写，重置完成状态" << "新期限 " + r.due;
            } else if (mode == WriteMode::IgnoreChange) {
                changes << "已忽略本次变更：" + disk.changeTitle();
            } else {
                changes << "指南未下，已发送站内升级提醒";
            }
            disk.initialChanged = false;
            disk.previousInitial.clear();
            disk.commentChanged = false;
            disk.previousComment.clear();
            disk.previousRoles = {};
        } else if (mode == WriteMode::EditGuide) {
            if (disk.revision != r.revision)
                throw QString("其他人已修改此单，未覆盖新版本。请重新读取后再编辑。");
            if (disk.awaitingDispatch &&
                (r.eDone || r.mDone || !r.electric.isEmpty() || !r.mechanical.isEmpty())) {
                disk.awaitingDispatch = false;
                changes << "确认指南进度";
            }
            if (disk.electric != r.electric)
                changes << "电气 " + showPerson(disk.electric) + " → " + showPerson(r.electric);
            if (disk.mechanical != r.mechanical)
                changes << "结构 " + showPerson(disk.mechanical) + " → " + showPerson(r.mechanical);
            // Preserve the click time across unrelated edits. Automatic sheet states have no click.
            auto finish = [&](const QString &role, bool wasDone, bool done, bool reassigned,
                              const QString &clicked, QString &saved) {
                if (!done) {
                    if (wasDone)
                        changes << role + "待完成";
                    saved.clear();
                } else if (!wasDone || reassigned || (!clicked.isEmpty() && clicked != saved)) {
                    saved = clicked.isEmpty() || clicked == saved ? now : clicked;
                    changes << role + "已完成 " +
                                   QDateTime::fromString(saved, Qt::ISODate)
                                       .toLocalTime()
                                       .toString("yyyy-MM-dd HH:mm:ss");
                }
            };
            finish("电气", disk.eDone, r.eDone, disk.electric != r.electric, r.electricFinished,
                   disk.electricFinished);
            finish("结构", disk.mDone, r.mDone, disk.mechanical != r.mechanical, r.mechanicalFinished,
                   disk.mechanicalFinished);
            if (disk.plan.start != r.plan.start)
                changes << (r.plan.start.isEmpty() ? QString("清除开始时间")
                                                   : "开始 " + localTime(r.plan.start));
            for (const auto &name : {"结构用时", "电气用时"})
                if (disk.field(name) != r.field(name))
                    changes << QString(name) +
                                   (r.field(name).isEmpty() ? QString("已清除") : " " + r.field(name));
            if (disk.plan.guideHours != r.plan.guideHours)
                changes << (r.plan.guideHours > 0 ? "指南预计用时 " + r.field("指南预计用时")
                                                  : QString("指南预计用时改为专业合计"));
            disk.plan = r.plan;
            if (disk.due != r.due)
                changes << (r.due.isEmpty() ? QString("清除期限") : "期限 " + r.due);
            if (disk.requirement() != r.requirement() || disk.kind != r.kind)
                changes << "需求类型 " + r.requirement();
            disk.kind = r.kind;
            if (disk.electric != r.electric)
                disk.manualElectric = true;
            if (disk.mechanical != r.mechanical)
                disk.manualMechanical = true;
            if (disk.due != r.due)
                disk.manualDue = true;
            if (disk.note != r.note)
                changes << "修改备注";
            disk.electric = r.electric;
            disk.mechanical = r.mechanical;
            disk.note = r.note;
            disk.due = r.due;
            disk.eDone = r.eDone;
            disk.mDone = r.mDone;
        } else if (mode == WriteMode::SyncSheet) {
            const bool production = reviewType(disk.id) == ReviewType::Production;
            auto &data = production ? disk.demand : disk.order;
            const auto &incoming = production ? r.demand : r.order;
            const auto previous = data;
            if (!production && !disk.fromOrders) {
                disk.fromOrders = true;
                changes << "关联建单明细";
            }
            if (!production && syncProgress(disk, incoming.value("订单状态").toString()))
                changes << (disk.awaitingDispatch ? "订单进入指南阶段，待指派" : "按订单状态自动完成");
            auto date = previous.value(production ? "要求完成时间" : "指南最晚下发日期").toString();
            if (!disk.manualDue && !r.due.isEmpty() && (disk.due.isEmpty() || disk.due == date) &&
                disk.due != r.due) {
                disk.due = r.due;
                changes << "期限 " + disk.due;
            }
            if (production) {
                auto sync = [&](QString &owner, bool &done, bool manual, QString original, QString next,
                                QString role) {
                    if (!manual && !next.isEmpty() &&
                        (owner.isEmpty() || owner == ownersOf(original).join("、")) && owner != next) {
                        owner = next;
                        done = false;
                        changes << role + " " + owner;
                    }
                };
                sync(disk.electric, disk.eDone, disk.manualElectric, previous.value("电气责任人").toString(),
                     r.electric, "电气");
                sync(disk.mechanical, disk.mDone, disk.manualMechanical,
                     previous.value("结构责任人").toString(), r.mechanical, "结构");
                if (!disk.mDone)
                    disk.mechanicalFinished.clear();
                if (!disk.eDone)
                    disk.electricFinished.clear();
            }
            if (disk.customer.isEmpty() && !r.customer.isEmpty()) {
                disk.customer = r.customer;
                changes << "补充客户信息";
            }
            for (auto it = incoming.begin(); it != incoming.end(); ++it)
                data.insert(it.key(), it.value());
            if (data != previous)
                changes << (production ? "同步生产问题" : "同步建单明细");
        } else {
            if (!disk.requestId.isEmpty() && disk.requestId != r.requestId)
                throw QString("流程 ID 与现有记录不符，已保留原文件。");
            const auto prior = disk.initialOpinion();
            const auto current = r.initialOpinion();
            // 缺字段可能是表单权限或配置改变，不能当作明确的清空操作。
            if (!prior.isEmpty() && current.isNull())
                throw QString("表单未返回原有的订单组长初审字段，请确认权限和字段配置。");
            if ((!disk.fetched.isEmpty() || !prior.isEmpty()) && prior != current) {
                if (!disk.initialChanged)
                    disk.previousInitial = prior;
                disk.initialChanged = true;
                changes << "订单组长初审内容变更";
            }
            const auto priorComment = disk.revisionComment();
            const auto comment = r.revisionComment();
            if (!comment.isNull() && (!disk.fetched.isEmpty() || !priorComment.isNull()) &&
                priorComment != comment) {
                if (!disk.commentChanged)
                    disk.previousComment = priorComment;
                disk.commentChanged = true;
                changes << "二次修改注释内容变更";
            }
            for (const auto &name : Record::trackedRoles()) {
                if (!r.opinions.contains(name)) {
                    if (disk.opinions.contains(name))
                        r.opinions.insert(name, disk.opinions.value(name));
                    continue;
                }
                const auto before = joinValue(disk.opinions.value(name));
                const auto after = joinValue(r.opinions.value(name));
                if ((!disk.fetched.isEmpty() || disk.opinions.contains(name)) &&
                    before.simplified() != after.simplified()) {
                    if (!disk.previousRoles.contains(name))
                        disk.previousRoles.insert(name, before);
                    changes << name + "内容变更";
                }
            }
            // 表单未返回字段时保留旧值，明确返回空值时才清空。
            for (auto name : {"已与研发确认信息内容", "行业特殊需求", "二次修改注释"})
                if (!r.opinions.contains(name) && disk.opinions.contains(name))
                    r.opinions.insert(name, disk.opinions.value(name));
            disk.attachments = r.attachments;
            if (disk.category() == ReviewType::Production) {
                // Keep the production row and its original worksheet columns independent of the OA form.
                if (disk.id != productionId || disk.reviewNumber().isEmpty() || disk.reviewNumber() != r.id)
                    throw QString("生产问题关联的评审号已改变，请刷新后重试。");
                for (const auto &name : Record::productionFields()) {
                    r.demand.remove(name);
                    if (disk.demand.contains(name))
                        r.demand.insert(name, disk.demand.value(name));
                }
            }
            disk.demand = r.demand;
            disk.opinions = r.opinions;
            disk.requestId = r.requestId;
            disk.fetched = now;
            if (!r.customer.isEmpty())
                disk.customer = r.customer;
            changes << "同步 OA 需求与意见";
        }
        if (changes.isEmpty())
            return disk;
        r = disk;
    } else {
        if (mode != WriteMode::New && mode != WriteMode::RefreshOA && mode != WriteMode::SyncSheet)
            throw QString("原记录已移除，请刷新。");
        if (r.imported.isEmpty())
            r.imported = now;
        changes << "创建评审";
        if (mode == WriteMode::SyncSheet && reviewType(r.id) != ReviewType::Production) {
            r.fromOrders = true;
            if (syncProgress(r, r.order.value("订单状态").toString()))
                changes << (r.awaitingDispatch ? "订单进入指南阶段，待指派" : "按订单状态自动完成");
        }
        if (!r.plan.start.isEmpty())
            changes << "开始 " + localTime(r.plan.start);
        for (const auto &name : {"指南预计用时", "结构用时", "电气用时", "结构完成时间", "电气完成时间"})
            if (!r.field(name).isEmpty())
                changes << QString(name) + " " + r.field(name);
        if (!r.electric.isEmpty())
            changes << "电气 " + r.electric;
        if (!r.mechanical.isEmpty())
            changes << "结构 " + r.mechanical;
        if (!r.due.isEmpty())
            changes << "期限 " + r.due;
    }
    if (auto reason = r.validate(); !reason.isEmpty())
        throw reason;
    r.revision = QUuid::createUuid().toString(QUuid::WithoutBraces);
    r.history.append(QJsonObject{{"at", now}, {"by", actor}, {"action", changes.join(" · ")}});
    auto bytes = QJsonDocument(access.protect(r.json())).toJson(QJsonDocument::Compact);
    if (bytes.size() > maxRecord)
        throw QString("单条超过 8 MB，未写入。");
    atomicWrite(path, bytes);
    cache.remove(path);
    return r;
}
Report Store::importFile(QString path, QString dir, QString actor, Sheet source) {
    access.require(dir);
    if (path.endsWith(".xlsx", Qt::CaseInsensitive)) {
        if (QFileInfo(path).fileName().startsWith("~$"))
            throw QString("选中了 Excel 的临时锁定文件，请选择文件名不以 ~$ 开头的原始工作簿。");
        return importWorkbook(readBytes(path, Workbook::maxBytes), source, dir, actor);
    }
    if (source != Sheet::Auto)
        throw QString("请选择本地 Excel 工作簿（*.xlsx）。");
    auto data = readBytes(path, 64 * 1024 * 1024);
    Report out;
    auto importOne = [&](QJsonValue value, int i) {
        try {
            if (value.toObject().contains("加密金额"))
                throw QString("请使用管理员导出的完整 JSON 迁移记录。");
            auto r = fields.parse(value.toObject());
            save(dir, r, WriteMode::New, actor);
            out.saved++;
            out.lastId = r.id;
        } catch (const QString &e) {
            out.issues << QString("第 %1 条  %2").arg(i).arg(e);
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
            throw QString("JSON 格式错误，位置 %1").arg(error.offset);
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
int Store::exportFile(const QString &dir, QString path, const QList<Record> &records, bool training) const {
    access.require(dir);
    if (QFileInfo(path).fileName().compare(Access::fileName(), Qt::CaseInsensitive) == 0)
        throw QString("请勿覆盖工作区权限文件。");
    if (QFileInfo(path).fileName().compare("engineers.json", Qt::CaseInsensitive) == 0)
        throw QString("请勿覆盖工程师名单。");
    if (QFileInfo(path).fileName().compare("work-items.json", Qt::CaseInsensitive) == 0)
        throw QString("请勿覆盖工作区任务文件。");
    if (QFileInfo(path).fileName().startsWith("review-", Qt::CaseInsensitive) &&
        QFileInfo(path).fileName().size() == 76)
        throw QString("请勿覆盖工作区记录，请另取文件名。");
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
        throw QString("没有符合条件的数据，训练样本需同时包含需求及有效意见。");
    atomicWrite(path, training ? lines : QJsonDocument(all).toJson(QJsonDocument::Indented));
    return int(all.size());
}

void Store::checkRevision(const QString &dir, const Record &record) const {
    access.require(dir);
    const QString path = QDir(dir).filePath(filename(record.id));
    if (QFileInfo(path).isSymLink() || readFile(path).revision != record.revision)
        throw QString("分工已发生变化，请刷新并核对后再通知。");
}

Report Store::importWorkbook(const QByteArray &data, Sheet source, QString dir, QString actor) {
    access.require(dir);
    return importRows(Workbook::read(data, source), dir, actor);
}

Report Store::importRows(const Workbook &book, const QString &dir, const QString &actor) {
    access.require(dir);
    Report out;
    out.issues = book.issues;
    QHash<QString, int> position;
    QList<Workbook::Row> merged;
    for (const auto &row : book.rows) {
        const auto &r = row.record;
        if (!position.contains(r.id)) {
            position.insert(r.id, merged.size());
            merged << row;
            continue;
        }
        ++out.skipped;
        if (r.category() == ReviewType::Production)
            continue;
        auto &first = merged[position.value(r.id)].record;
        for (auto it = r.order.begin(); it != r.order.end(); ++it)
            if (first.order.value(it.key()).toString().isEmpty() ||
                (it.key() == "订单状态" && it.value() == "指南"))
                first.order.insert(it.key(), it.value());
        if (first.customer.isEmpty())
            first.customer = r.customer;
        if (first.due.isEmpty())
            first.due = r.due;
    }
    for (const auto &row : std::as_const(merged)) {
        const auto &r = row.record;
        try {
            const QString path = QDir(dir).filePath(filename(r.id));
            auto before = QFileInfo::exists(path) ? readFile(path).revision : QString();
            auto saved = save(dir, r, WriteMode::SyncSheet, actor);
            if (before == saved.revision) {
                ++out.skipped;
                continue;
            }
            if (before.isEmpty())
                ++out.saved;
            else
                ++out.updated;
            out.lastId = r.id;
        } catch (const QString &e) {
            out.issues << QString("第 %1 行  %2").arg(row.number).arg(e);
        }
    }
    return out;
}

void Store::saveEngineers(const QString &dir, const Engineers &previous, const Engineers &next) {
    access.require(dir);
    const auto path = rosterPath(dir);
    QLockFile lock(path + ".lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock(1800) || readEngineers(dir).entries != previous.entries)
        throw QString("名单正在保存或已更新，请刷新后重试。");
    if (next.entries.isEmpty() || next.names().size() != next.entries.size())
        throw QString("名单为空或姓名重复，请核对 OA 人员。");
    for (auto it = next.entries.begin(); it != next.entries.end(); ++it) {
        const auto entry = it.value().toObject();
        const bool local = Engineers::localId(it.key()) && entry.value("manual").toBool() &&
                           entry.value("owner") == entry.value("name");
        if ((!numericId(it.key()) && !local) || !personError(entry["owner"].toString()).isEmpty() ||
            !QStringList{"", "结构", "电气"}.contains(entry["role"].toString()))
            throw QString("请检查人员编号、姓名及专业。");
    }
    atomicWrite(path, QJsonDocument(next.entries).toJson(QJsonDocument::Compact));
}

void Store::saveTask(const QString &dir, QJsonObject item) {
    access.require(dir);
    auto path = QDir(dir).filePath("work-items.json");
    QLockFile lock(path + ".lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock(1800))
        throw QString("其他人正在保存任务或工作区不可写。");
    auto all = readTasks(dir);
    auto version = item.value("revision").toString();
    item["revision"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (version.isEmpty())
        all.prepend(item);
    else {
        int i = 0;
        while (i < all.size() && all.at(i).toObject().value("revision").toString() != version)
            ++i;
        if (i == all.size())
            throw QString("此任务已被其他人更新，请刷新后再编辑。");
        all.replace(i, item);
    }
    auto data = QJsonDocument(all).toJson(QJsonDocument::Compact);
    if (data.size() > maxRecord)
        throw QString("任务文件已超过 8 MB。");
    atomicWrite(path, data);
}

// Members can update only the note, without decrypting or rewriting other fields.
void Store::saveNote(const QString &dir, const Record &record, const QString &text, const QString &actor) {
    if (text.size() > 8000)
        throw QString("备注最多 8000 字。");
    auto path = QDir(dir).filePath(filename(record.id));
    QLockFile lock(path + ".lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock(1800) || QFileInfo(path).isSymLink())
        throw QString("记录正在保存或不可写。");
    auto obj = QJsonDocument::fromJson(readBytes(path, maxRecord)).object();
    if (record.revision.isEmpty() || obj.value("revision") != record.revision ||
        obj.value("评审单号") != record.id || !Record::supportsSchema(obj.value("schema")) ||
        !obj.value("指南").isObject())
        throw QString("此评审已被修改，请刷新后重新核对备注。");
    auto guide = obj.value("指南").toObject();
    if (guide.value("备注").toString() == text)
        return;
    guide["备注"] = text;
    obj["指南"] = guide;
    obj["schema"] = qMax(2, obj.value("schema").toInt());
    auto log = obj.value("变更记录").toArray();
    log.append(QJsonObject{{"at", clockNow()}, {"by", actor}, {"action", "修改备注"}});
    obj["变更记录"] = log;
    obj["revision"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if (bytes.size() > maxRecord)
        throw QString("记录超过 8 MB，未写入。");
    atomicWrite(path, bytes);
    cache.remove(path);
}
