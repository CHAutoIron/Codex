#include "review.h"
#include <QTextDocumentFragment>

QString clockNow() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}
QString localTime(QString iso) {
    return QDateTime::fromString(iso, Qt::ISODate).toLocalTime().toString("yyyy-MM-dd HH:mm");
}
QString normalizeId(QString id) {
    return id.trimmed().toUpper();
}
static bool standardReview(const QString &id) {
    const auto mark = normalizeId(id);
    return mark.startsWith("8A") || mark.startsWith("8P") || mark.startsWith("PD");
}
bool batchReview(const QString &id) {
    return standardReview(id) || reviewType(id) == ReviewType::Upgrade;
}
ReviewType reviewType(const QString &id) {
    const auto mark = normalizeId(id);
    if (standardReview(mark) || mark.startsWith("MG-"))
        return ReviewType::New;
    if (mark.startsWith("SCWT-"))
        return ReviewType::Production;
    if (mark.startsWith("MGSJ"))
        return ReviewType::Upgrade;
    return ReviewType::Other;
}
bool numericId(const QString &s) {
    static const QRegularExpression re("^[0-9]{1,24}$");
    return re.match(s).hasMatch();
}
QString plain(QJsonValue v) {
    QString s = v.toVariant().toString();
    static const QRegularExpression br(R"(<\s*(?:br\s*/?|/\s*(?:p|div|li|tr|h[1-6]))\s*>)",
                                       QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tag(R"(</?[A-Za-z][A-Za-z0-9:_-]*(?:\s+[^<>]*)?/?>)");
    static const QRegularExpression entity(R"(&(?:#\d+|#x[0-9a-fA-F]+|[A-Za-z]+);)");
    s.replace(br, "\n").remove(tag);
    if (s.contains('&')) {
        QString out;
        qsizetype cursor = 0;
        auto it = entity.globalMatch(s);
        while (it.hasNext()) {
            auto match = it.next();
            out += s.mid(cursor, match.capturedStart() - cursor);
            out +=
                QTextDocumentFragment::fromHtml("x" + match.captured() + "x").toPlainText().mid(1).chopped(1);
            cursor = match.capturedEnd();
        }
        s = out + s.mid(cursor);
    }
    QStringList parts;
    for (auto line : s.split('\n')) {
        line = line.simplified();
        if (!line.isEmpty())
            parts << line;
    }
    return parts.join('\n');
}
QString joinValue(QJsonValue v) {
    if (v.isArray()) {
        QStringList a;
        for (auto x : v.toArray())
            a << joinValue(x);
        return a.join("、");
    }
    if (v.isObject())
        return QString::fromUtf8(QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact));
    return v.toVariant().toString();
}
QString first(QJsonObject obj, QStringList keys) {
    for (auto &key : keys) {
        auto s = plain(obj.value(key));
        if (!s.isEmpty())
            return s;
    }
    return {};
}
QString personError(QString s) {
    static const QRegularExpression bad(R"([,，、;；|/\\\r\n\t])");
    if (s.size() > 64 || s.contains(bad) || s.contains(QChar(0)))
        return "每个职责只能填一位负责人，请勿使用名单分隔符号。";
    return {};
}
QStringList ownersOf(QString text) {
    static const QRegularExpression separator(R"([、/，,;；|]+)");
    QStringList names;
    for (auto name : text.split(separator, Qt::SkipEmptyParts)) {
        name = name.trimmed();
        if (!name.isEmpty() && !names.contains(name))
            names << name;
    }
    return names;
}
QString Record::reviewNumber() const {
    if (reviewType(id) != ReviewType::Production)
        return id;
    const auto info = normalizeId(demand.value("评审信息").toString());
    static const QRegularExpression separator("[：:]");
    const auto colon = info.indexOf(separator);
    const auto number = info.mid(colon + 1).trimmed();
    // Also accept an unprefixed review number, but never use a material code as the review.
    static const QRegularExpression code(R"(^([A-Z0-9]+(?:[-._][A-Z0-9]+)+)(?=$|[\s,，;；、/]))");
    const auto mark = code.match(number).captured(1);
    if (colon < 0 && reviewType(mark) == ReviewType::Other)
        return {};
    return mark;
}
QStringList Record::productionFields() {
    return {"生产订单号",   "料号",         "产品系列",       "订单备注",         "评审信息",
            "开工日期",     "序列号",       "是否已升级指南", "指南或方案缺陷类", "设计问题描述（汇总）",
            "指南漏料",     "设计缺陷",     "结构责任人",     "电气责任人",       "工艺要求处理措施",
            "要求完成时间", "实际完成时间", "是否延期"};
}
QStringList Record::productionDefaults() {
    return {"评审单号", "是否已升级指南", "指南或方案缺陷类", "设计问题描述（汇总）", "指南漏料",
            "设计缺陷", "结构责任人",     "电气责任人",       "工艺要求处理措施",     "要求完成时间"};
}
QString Record::requirement() const {
    if (!kind.isEmpty())
        return kind;
    const auto mark = normalizeId(reviewNumber());
    if (mark.startsWith("8A") || mark.startsWith("PD") || mark.startsWith("MG"))
        return "绕线";
    if (mark.startsWith("8P"))
        return "性能";
    return {};
}
bool Engineers::localId(const QString &id) {
    return id.startsWith("local-") && !QUuid(id.mid(6)).isNull();
}
void Engineers::addManual(QString name, QString role, QString id) {
    name = name.trimmed();
    id = id.trimmed();
    if (name.isEmpty() || !personError(name).isEmpty() || name.contains('<') || name.contains('>'))
        throw QString("请输入一位成员的完整姓名。");
    if (role != "结构" && role != "电气")
        throw QString("请选择工程师专业。");
    if (!id.isEmpty() && (!numericId(id) || id.startsWith('0')))
        throw QString("OA 编号请填写非零开头的数字，或留空。");
    if (entries.contains(id))
        throw QString("此 OA 编号已在名单中。");
    for (auto row : entries) {
        auto entry = row.toObject();
        if (entry.value("name") == name || entry.value("owner") == name)
            throw QString("名单中已有此姓名，请核对人员。重名请使用 OA 导入。");
    }
    if (id.isEmpty())
        id = "local-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    entries[id] = QJsonObject{{"owner", name}, {"name", name}, {"role", role}, {"manual", true}};
}
Engineers Engineers::withDepartment(const QMap<QString, QString> &people) const {
    Engineers next;
    QMap<QString, QString> roster = people;
    QMap<QString, QString> local;
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        auto row = it.value().toObject();
        if (!row.value("manual").toBool())
            continue;
        auto name = row.value("name").toString();
        if (localId(it.key()))
            local.insert(name, it.key());
        else if (!roster.contains(it.key()))
            roster.insert(it.key(), name);
    }
    QHash<QString, int> counts;
    for (const auto &name : std::as_const(roster))
        ++counts[name];
    for (auto it = local.cbegin(); it != local.cend(); ++it) {
        if (counts.value(it.key()) == 0)
            roster.insert(it.value(), it.key());
        else if (counts.value(it.key()) > 1)
            throw QString("手动成员“%1”在 OA 中重名，请先绑定 OA 编号。").arg(it.key());
    }
    for (auto it = roster.cbegin(); it != roster.cend(); ++it) {
        const auto name = it.value();
        auto prior = entries.value(it.key()).toObject();
        if (local.contains(name) && prior.isEmpty())
            prior = entries.value(local.value(name)).toObject();
        const auto owner = counts.value(name) > 1 ? name + " (" + it.key() + ")" : name;
        QJsonObject row{{"name", name}, {"owner", owner}, {"role", prior.value("role").toString()}};
        if (prior.value("manual").toBool())
            row["manual"] = true;
        next.entries[it.key()] = row;
    }
    return next;
}
QStringList Engineers::names(QString role) const {
    QStringList result;
    for (auto entry : entries) {
        auto item = entry.toObject();
        if (role.isEmpty() || item.value("role") == role)
            result << item.value("owner").toString();
    }
    result.removeAll("");
    result.removeDuplicates();
    result.sort();
    return result;
}
QString Engineers::owner(QString login, const QString &id) const {
    if (login.isEmpty())
        return {};
    if (entries.contains(id))
        return entries.value(id).toObject().value("owner").toString();
    for (auto it = entries.begin(); it != entries.end(); ++it)
        if (it.value().toObject().value("name") == login && !localId(it.key()))
            return {};
    return login;
}
bool Record::assignedTo(const QString &person) const {
    return !person.isEmpty() && (ownersOf(electric).contains(person) || ownersOf(mechanical).contains(person));
}
QString Record::state() const {
    if (eDone && mDone)
        return "已完成";
    if (awaitingDispatch || (!eDone && electric.isEmpty()) || (!mDone && mechanical.isEmpty()))
        return "待指派";
    return "编写中";
}
bool Record::overdue() const {
    return !due.isEmpty() && due < QDate::currentDate().toString(Qt::ISODate) && state() != "已完成";
}
bool Record::mine(const QString &person) const {
    return pendingFor(person) != 0;
}
int Record::pendingFor(const QString &person) const {
    if (person.isEmpty())
        return 0;
    return (ownersOf(electric).contains(person) && !eDone ? 1 : 0) |
           (ownersOf(mechanical).contains(person) && !mDone ? 2 : 0);
}
bool Record::fillVacancies(const QString &e, const QString &m, const QString &deadline,
                           const WorkPlan &schedule) {
    if (state() == "已完成")
        return false;
    bool updated = false;
    if (!eDone && electric.isEmpty() && !e.trimmed().isEmpty()) {
        electric = e.trimmed();
        updated = true;
    }
    if (!mDone && mechanical.isEmpty() && !m.trimmed().isEmpty()) {
        mechanical = m.trimmed();
        updated = true;
    }
    if (due.isEmpty() && !deadline.isEmpty() && state() != "已完成") {
        due = deadline;
        updated = true;
    }
    if (plan.start.isEmpty() && !schedule.start.isEmpty() && electricFinished.isEmpty() &&
        mechanicalFinished.isEmpty()) {
        plan.start = schedule.start;
        updated = true;
    }
    if (!plan.guideHours && schedule.guideHours > 0) {
        plan.guideHours = schedule.guideHours;
        updated = true;
    }
    if (!plan.electricHours && schedule.electricHours > 0 && !eDone) {
        plan.electricHours = schedule.electricHours;
        updated = true;
    }
    if (!plan.mechanicalHours && schedule.mechanicalHours > 0 && !mDone) {
        plan.mechanicalHours = schedule.mechanicalHours;
        updated = true;
    }
    return updated;
}
static QString extraOpinion(QString label) {
    label = plain(label).simplified().remove(' ');
    if (label.endsWith(':') || label.endsWith("："))
        label.chop(1);
    if (label == "已与研发确认信息" || label == "已与研发确认信息内容")
        return "已与研发确认信息内容";
    if (label == "行业特殊需求" || label == "二次修改注释")
        return label;
    return {};
}
const QStringList &Record::trackedRoles() {
    static const QStringList names{"电气负责人意见", "结构负责人意见"};
    return names;
}
QString Record::changeTitle() const {
    QStringList names;
    if (initialChanged)
        names << "订单组长初审";
    if (commentChanged)
        names << "二次修改注释";
    for (const auto &name : trackedRoles())
        if (previousRoles.contains(name))
            names << name;
    return names.join("、");
}
QString Record::revisionComment() const {
    for (const auto *obj : {&opinions, &demand})
        for (auto it = obj->begin(); it != obj->end(); ++it)
            if (extraOpinion(it.key()) == "二次修改注释") {
                const auto text = joinValue(it.value()).simplified();
                return text.isEmpty() ? QStringLiteral("") : text;
            }
    return {};
}
static bool initialLabel(QString label) {
    static const QRegularExpression pattern(R"(^(?:订单)?组长初审(?:意见|内容)?[：:]?$)");
    return pattern.match(plain(label).simplified().remove(' ')).hasMatch();
}
QString Record::initialOpinion() const {
    // 旧版的普通表单将初审保存在需求信息中。
    for (const auto *fields : {&opinions, &demand})
        for (auto it = fields->constBegin(); it != fields->constEnd(); ++it)
            if (initialLabel(it.key())) {
                const auto text = joinValue(it.value()).simplified();
                return text.isEmpty() ? QStringLiteral("") : text;
            }
    return {};
}
QString Record::validate() const {
    static const QRegularExpression mark(R"(^[\p{L}0-9][\p{L}0-9._()/\-]{0,99}$)");
    if (!mark.match(id).hasMatch() || id == "无" || id == "無")
        return "缺少有效评审单号，请核对 field8752 或 field10433。";
    if (!requestId.isEmpty() && !numericId(requestId))
        return "requestid 应为纯数字。";
    if (!kind.isEmpty() && kind != "绕线" && kind != "性能")
        return "需求类型无效。";
    for (const auto &people : {electric, mechanical}) {
        if (reviewType(id) != ReviewType::Production) {
            if (!personError(people).isEmpty())
                return "电气及结构字段各限一人，不能填入名单。";
        } else {
            auto names = ownersOf(people);
            if ((!people.isEmpty() && names.isEmpty()) || names.size() > 20)
                return "生产责任人名单无效。";
            for (const auto &name : names)
                if (!personError(name).isEmpty())
                    return "生产责任人格式无效。";
        }
    }
    if (!due.isEmpty() && !QDate::fromString(due, Qt::ISODate).isValid())
        return "截止日期无效。";
    if (!imported.isEmpty() && !QDateTime::fromString(imported, Qt::ISODate).isValid())
        return "导入时间无效。";
    for (double hours : {plan.electricHours, plan.mechanicalHours, plan.guideHours})
        if (!qIsFinite(hours) || hours < 0 || hours > 9999)
            return "预计用时应在 0 至 9999 小时之间。";
    for (const auto &at : {plan.start, electricFinished, mechanicalFinished})
        if (!at.isEmpty() && !QDateTime::fromString(at, Qt::ISODate).isValid())
            return "开始时间或完成时间无效。";
    if (!plan.start.isEmpty())
        for (const auto &at : {electricFinished, mechanicalFinished})
            if (!at.isEmpty() &&
                QDateTime::fromString(at, Qt::ISODate) < QDateTime::fromString(plan.start, Qt::ISODate))
                return "完成时间早于开始时间，请先调整开始时间。";
    if (note.size() > 8000 || customer.size() > 512)
        return "客户名称或备注过长。";
    return {};
}
QStringList Record::columns() {
    return {"评审单号", "客户名称", "指南进度",     "电气负责人",   "结构负责人",   "截止日期",
            "导入日期", "流程 ID",  "最近获取",     "备注",         "需求类型",     "开始时间",
            "结构用时", "电气用时", "结构完成时间", "电气完成时间", "指南预计用时", "指南完成时间"};
}
QString Record::field(const QString &label) const {
    switch (columns().indexOf(label)) {
    case 0:
        return reviewNumber();
    case 1:
        return customer;
    case 2:
        return state();
    case 3:
        return electric;
    case 4:
        return mechanical;
    case 5:
        return due;
    case 6:
        return localTime(imported).left(10);
    case 7:
        return requestId;
    case 8:
        return localTime(fetched);
    case 9:
        return note;
    case 10:
        return requirement();
    case 11:
        return localTime(plan.start);
    case 12:
    case 13: {
        const auto hours = label == "结构用时" ? plan.mechanicalHours : plan.electricHours;
        return hours > 0 ? QString::number(hours, 'g', 8) + " 小时" : QString();
    }
    case 14:
    case 15:
        return QDateTime::fromString(label == "结构完成时间" ? mechanicalFinished : electricFinished,
                                     Qt::ISODate)
            .toLocalTime()
            .toString("yyyy-MM-dd HH:mm:ss");
    case 16:
        return plan.estimate() > 0 ? QString::number(plan.estimate(), 'f', 2) + " 小时" : QString();
    case 17:
        if (!eDone || !mDone || electricFinished.isEmpty() || mechanicalFinished.isEmpty())
            return {};
        return qMax(QDateTime::fromString(electricFinished, Qt::ISODate),
                    QDateTime::fromString(mechanicalFinished, Qt::ISODate))
            .toLocalTime()
            .toString("yyyy-MM-dd HH:mm:ss");
    default:
        return joinValue(order.contains(label) ? order.value(label) : demand.value(label));
    }
}
QJsonObject Record::json() const {
    QJsonObject owners{{"需求类型", kind},
                       {"来自建单明细", fromOrders},
                       {"开始时间", plan.start},
                       {"指南预计用时", plan.guideHours},
                       {"结构用时", plan.mechanicalHours},
                       {"电气用时", plan.electricHours},
                       {"结构完成时间", mechanicalFinished},
                       {"电气完成时间", electricFinished},
                       {"初审变更", initialChanged},
                       {"变更前初审", previousInitial},
                       {"注释变更", commentChanged},
                       {"变更前注释", previousComment},
                       {"变更前专业意见", previousRoles},
                       {"重新编写", reopened},
                       {"已同步订单状态", statusApplied},
                       {"待重新指派", awaitingDispatch},
                       {"手动截止", manualDue},
                       {"手动电气", manualElectric},
                       {"手动结构", manualMechanical},
                       {"电气负责人", electric},
                       {"结构负责人", mechanical},
                       {"电气已完成", eDone},
                       {"结构已完成", mDone},
                       {"截止日期", due},
                       {"备注", note}};
    QJsonArray files;
    for (const auto &a : attachments)
        files.append(
            QJsonObject{{"name", a.name}, {"size", a.size}, {"imageId", a.imageId}, {"field", a.field}});
    return {{"附件", files},          {"建单信息", order},   {"schema", 3},        {"评审单号", id},
            {"requestid", requestId}, {"客户名", customer},  {"需求信息", demand}, {"评审意见", opinions},
            {"导入时间", imported},   {"最近获取", fetched}, {"指南", owners},     {"revision", revision},
            {"变更记录", history}};
}

bool Fields::load(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    auto cfg = QJsonDocument::fromJson(f.readAll()).object();
    upgradeFields = cfg["UPGRADE_FIELDS"].toObject();
    upgradeRoles = cfg["UPGRADE_OPINION_FIELDS"].toObject();
    roles = cfg["OPINION_FIELDS"].toObject();
    options = cfg["OPTION_LABEL_MAP"].toObject();
    for (auto key : {"EXCLUDED_LABELS", "TRAINING_EXCLUDED_LABELS"})
        for (auto x : cfg[key].toArray())
            excluded.insert(x.toString());
    for (auto x : cfg["PLACEHOLDER_VALUES"].toArray())
        placeholders.insert(x.toString());
    return !upgradeFields.isEmpty() && !upgradeRoles.isEmpty() && !roles.isEmpty() && !options.isEmpty() &&
           !excluded.isEmpty() && placeholders.contains("");
}
bool Fields::valid(QJsonValue v) const {
    return !v.isNull() && !v.isUndefined() && !placeholders.contains(joinValue(v).trimmed().toLower());
}
QJsonValue Fields::value(QJsonValue raw, QJsonObject meta, QString fid) const {
    if (!raw.isObject())
        return plain(raw);
    auto field = raw.toObject();
    auto special = field.value("specialobj");
    QStringList names;
    if (special.isObject()) {
        for (auto item : special.toObject()["filedatas"].toArray()) {
            auto file = plain(item.toObject()["filename"]);
            if (!file.isEmpty() && !names.contains(file))
                names << file;
        }
        if (!names.isEmpty())
            return QJsonArray::fromStringList(names);
        auto name = first(special.toObject(), {"name", "text", "label"});
        if (!name.isEmpty())
            return name;
    }
    for (auto item : special.toArray()) {
        auto name = first(item.toObject(), {"name", "tips"});
        if (!name.isEmpty() && !names.contains(name))
            names << name;
    }
    if (!names.isEmpty())
        return names.join("、");
    auto s = first(field, {"value", "fieldvalue"});
    auto type = plain(meta["htmltype"]);
    if (!valid(s))
        return {};
    auto dict = options.value(fid).toObject();
    for (auto opt : meta.value("selectattr").toObject().value("selectitemlist").toArray()) {
        auto item = opt.toObject();
        auto key = plain(item.value("selectvalue")), label = plain(item.value("selectname"));
        if (!key.isEmpty() && !label.isEmpty())
            dict.insert(key, label);
    }
    if (type != "3" && type != "5" && dict.isEmpty())
        return s;
    for (auto code : s.split(QRegularExpression("[,，;；]"), Qt::SkipEmptyParts)) {
        code = code.trimmed();
        QString name = dict.value(code).toString("未映射编码：" + code);
        if (!names.contains(name))
            names << name;
    }
    return names.join("、");
}
static QJsonValue getField(const QJsonObject &data, const QString &id) {
    return data.contains("field" + id) ? data.value("field" + id) : data.value(id);
}
Record Fields::parse(QJsonObject obj, QString requestId, QString expected) const {
    Record r;
    if (obj.value("data").toObject().contains("maindata"))
        obj = obj["data"].toObject();
    r.requestId = requestId.isEmpty() ? first(obj, {"requestid", "requestId"}) : requestId;
    if (obj.contains("maindata")) {
        auto data = obj["maindata"].toObject();
        auto info = obj.value("tableInfo");
        auto map = info.toObject()["main"].toObject()["fieldinfomap"].toObject();
        for (auto tab : info.toArray()) {
            map = tab.toObject()["fieldinfomap"].toObject();
            if (!map.isEmpty())
                break;
        }
        if (r.requestId.isEmpty())
            r.requestId = first(obj.value("params").toObject(), {"requestid", "requestId"});
        const bool upgrade = !getField(data, "10433").isUndefined();
        if (data.isEmpty() || (map.isEmpty() && !upgrade))
            throw QString("缺少 maindata 或 fieldinfomap，请确认 OA 表单权限和格式。");
        auto mark = getField(data, upgrade ? "10433" : "8752");
        r.attachments = Attachment::fromForm(obj);
        r.id = normalizeId(mark.isObject() ? first(mark.toObject(), {"value", "fieldvalue"}) : plain(mark));
        QSet<QString> skip;
        const auto &opinionMap = upgrade ? upgradeRoles : roles;
        for (auto it = opinionMap.begin(); it != opinionMap.end(); ++it) {
            auto id = it.value().toString();
            skip.insert(id);
            if ((initialLabel(it.key()) || !extraOpinion(it.key()).isEmpty() ||
                 Record::trackedRoles().contains(it.key())) &&
                getField(data, id).isUndefined())
                continue;
            auto v = value(getField(data, id), map.value(id).toObject(), id);
            r.opinions[it.key()] = valid(v) ? v : QJsonValue("");
        }
        if (upgrade) {
            for (auto it = upgradeFields.begin(); it != upgradeFields.end(); ++it) {
                const auto fid = it.key(), label = it.value().toString();
                auto meta = map.value(fid).toObject();
                if (meta.isEmpty())
                    meta = map.value("field" + fid).toObject();
                const auto v = value(getField(data, fid), meta, fid);
                if (valid(v))
                    r.demand.insert(label, v);
            }
        }
        for (auto it = map.begin(); it != map.end(); ++it) {
            auto meta = it.value().toObject();
            if (meta.isEmpty())
                continue;
            QString fid = it.key();
            if (fid.startsWith("field"))
                fid.remove(0, 5);
            auto label = plain(meta.value("fieldlabel"));
            if (label.isEmpty())
                label = "字段" + fid;
            if (fid == "8752" || skip.contains(fid) || excluded.contains(label))
                continue;
            QString detail = plain(meta.value("isdetail")).toLower();
            if (!QStringList{"0", "false", "none", ""}.contains(detail))
                continue;
            auto v = value(getField(data, fid), meta, fid);
            const auto opinion = initialLabel(label) ? QString("订单组长初审") : extraOpinion(label);
            if (!opinion.isEmpty()) {
                if (!getField(data, fid).isUndefined())
                    r.opinions[opinion] = valid(v) ? v : QJsonValue("");
                continue;
            }
            if (upgrade)
                continue;
            if (valid(v)) {
                if (r.demand.contains(label))
                    label += " (" + fid + ")";
                r.demand.insert(label, v);
            }
        }
        if (!upgrade) {
            const auto people = getField(data, "8754").toObject()["specialobj"];
            const auto applicant = people.isArray() ? people.toArray().at(0).toObject() : people.toObject();
            const auto name = plain(applicant.value("name"));
            if (!name.isEmpty())
                r.demand["申请人"] = name;
        }
        r.fetched = clockNow();
    } else {
        if (!obj.contains("评审单号") && !(obj.contains("input") && obj.contains("id")))
            throw QString("无法辨识此 JSON 记录。");
        if (obj.contains("schema") && !Record::supportsSchema(obj.value("schema")))
            throw QString("数据版本较新，请先更新程序。");
        r.id = normalizeId(first(obj, {"评审单号", "id"}));
        r.customer = obj.value("客户名").toString();
        r.order = obj.value("建单信息").toObject();
        for (auto a : obj.value("附件").toArray()) {
            auto f = a.toObject();
            r.attachments.append({f.value("name").toString(), f.value("size").toString(),
                                  f.value("imageId").toString(), f.value("field").toString()});
        }
        r.demand = obj.value("需求信息").toObject();
        if (r.demand.isEmpty())
            r.demand = obj.value("input").toObject();
        if (r.demand.contains("基本信息") || r.demand.contains("需求字段")) {
            auto merged = r.demand.value("基本信息").toObject(), detail = r.demand.value("需求字段").toObject();
            for (auto it = detail.begin(); it != detail.end(); ++it)
                merged[it.key()] = it.value();
            r.demand = merged;
        }
        for (auto k : {"评审意见", "评审意见（训练目标）", "target"}) {
            r.opinions = obj.value(k).toObject();
            if (!r.opinions.isEmpty())
                break;
        }
        r.imported = obj.value("导入时间").toString();
        r.fetched = obj.value("最近获取").toString();
        r.revision = obj.value("revision").toString();
        r.history = obj.value("变更记录").toArray();
        auto a = obj.value("指南").toObject();
        r.kind = a.value("需求类型").toString();
        if (r.kind == "绕组")
            r.kind = "绕线";
        else if (r.kind == "动态")
            r.kind = "性能";
        r.initialChanged = a.value("初审变更").toBool();
        r.previousInitial = a.value("变更前初审").toString();
        r.commentChanged = a.value("注释变更").toBool();
        r.previousComment = a.value("变更前注释").toString();
        const auto before = a.value("变更前专业意见").toObject();
        for (const auto &name : Record::trackedRoles())
            if (before.value(name).isString())
                r.previousRoles.insert(name, before.value(name));
        r.reopened = a.value("重新编写").toBool();
        r.statusApplied = a.value("已同步订单状态").toBool();
        r.awaitingDispatch = a.value("待重新指派").toBool();
        r.manualDue = a.value("手动截止").toBool();
        r.manualElectric = a.value("手动电气").toBool();
        r.manualMechanical = a.value("手动结构").toBool();
        r.electric = a.value("电气负责人").toString().trimmed();
        r.mechanical = a.value("结构负责人").toString().trimmed();
        r.eDone = a.value("电气已完成").toBool();
        r.mDone = a.value("结构已完成").toBool();
        // Prior releases copied the required 技术要求 column into each imported order.
        r.fromOrders = reviewType(r.id) != ReviewType::Production &&
                       a.value("来自建单明细").toBool(r.order.contains("技术要求") || r.statusApplied);
        r.plan.start = a.value("开始时间").toString();
        r.plan.guideHours = a.value("指南预计用时").toDouble();
        r.plan.mechanicalHours = a.value("结构用时").toDouble();
        r.plan.electricHours = a.value("电气用时").toDouble();
        if (r.eDone)
            r.electricFinished = a.value("电气完成时间").toString();
        if (r.mDone)
            r.mechanicalFinished = a.value("结构完成时间").toString();
        r.due = a.value("截止日期").toString();
        r.note = a.value("备注").toString();
    }
    // 兼容旧工作区把补充意见保存在需求信息中的记录。
    for (const auto &key : r.demand.keys()) {
        const auto label = extraOpinion(key);
        if (!label.isEmpty()) {
            auto v = r.demand.value(key);
            r.demand.remove(key);
            if (!r.opinions.contains(label))
                r.opinions[label] = v;
        }
    }
    if (r.customer.isEmpty())
        r.customer = first(
            r.demand, {"客户", "客户名称", "客户名", "客戶", "客戶名", "客戶名稱", "客户全称", "最终客户"});
    if (!expected.isEmpty() && normalizeId(expected) != r.id)
        throw QString("表单单号与查询单号不一致，已停止写入。");
    if (auto err = r.validate(); !err.isEmpty())
        throw err;
    return r;
}
QJsonObject Fields::training(const Record &r) const {
    QJsonObject input, target;
    for (auto it = r.demand.begin(); it != r.demand.end(); ++it) {
        if (excluded.contains(it.key()) || roles.contains(it.key()))
            continue;
        QJsonValue v = it.value();
        if (v.isObject()) {
            auto obj = v.toObject();
            for (auto k : {"显示值", "选项名称", "文件名"})
                if (obj.contains(k)) {
                    v = obj.value(k);
                    break;
                }
            if (v.isObject()) {
                for (auto k : {"原始值", "原始选项编码", "未映射编码"})
                    obj.remove(k);
                if (obj.isEmpty())
                    continue;
                v = obj;
            }
        }
        if (valid(v))
            input[it.key()] = v;
    }
    for (auto it = r.opinions.begin(); it != r.opinions.end(); ++it) {
        QJsonValue v = it.value();
        if (valid(v) && !QStringList{"无", "暂无", "未填写", "未审核", "無", "未填寫", "暫無"}.contains(
                            joinValue(v).trimmed()))
            target[it.key()] = v;
    }
    if (input.isEmpty() || target.isEmpty())
        return {};
    return {{"id", r.id}, {"input", input}, {"target", target}};
}
static QJsonArray rows(QJsonValue obj, int depth = 0) {
    if (obj.isArray())
        return obj.toArray();
    if (depth > 3)
        return {};
    for (auto k : {"datas", "data", "result", "rows", "records"}) {
        auto v = obj.toObject().value(k);
        if (v.isArray() || v.isObject()) {
            auto a = rows(v, depth + 1);
            if (!a.isEmpty())
                return a;
        }
    }
    return {};
}
QString lookupId(QJsonValue response, QString mark) {
    auto list = rows(response);
    QSet<QString> matches;
    for (auto x : list) {
        auto obj = x.toObject();
        auto id = first(obj, {"requestid", "requestId", "requestidspan", "randomFieldId", "randomField2"});
        auto name = normalizeId(first(obj, {"requestmark", "requestMark", "mark", "requestmarkspan"}));
        if (numericId(id) && (name == normalizeId(mark) || (name.isEmpty() && list.size() == 1)))
            matches.insert(id);
    }
    if (matches.size() != 1)
        throw QString(matches.isEmpty() ? "没有唯一符合的流程，请核对单号与查询权限。"
                                        : "单号对应多个流程，请使用 requestid 查询。");
    return *matches.constBegin();
}
