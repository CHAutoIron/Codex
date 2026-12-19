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
            out += QTextDocumentFragment::fromHtml("x" + match.captured() + "x")
                       .toPlainText()
                       .sliced(1)
                       .chopped(1);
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
        return "每個職責只能填一位負責人，請勿使用名單分隔符號。";
    return {};
}
QString Record::state() const {
    if (electric.isEmpty() || mechanical.isEmpty())
        return "待指派";
    return eDone && mDone ? "已完成" : "編寫中";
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
    return (electric == person && !eDone ? 1 : 0) | (mechanical == person && !mDone ? 2 : 0);
}
bool Record::fillVacancies(const QString &e, const QString &m) {
    bool updated = false;
    if (electric.isEmpty() && !e.trimmed().isEmpty()) {
        electric = e.trimmed();
        updated = true;
    }
    if (mechanical.isEmpty() && !m.trimmed().isEmpty()) {
        mechanical = m.trimmed();
        updated = true;
    }
    return updated;
}
QString Record::validate() const {
    static const QRegularExpression mark(R"(^[\p{L}0-9][\p{L}0-9._()/\-]{0,99}$)");
    if (!mark.match(id).hasMatch() || id == "无" || id == "無")
        return "缺少有效評審單號，請核對 field8752。";
    if (!requestId.isEmpty() && !numericId(requestId))
        return "requestid 應為純數字。";
    if (!personError(electric).isEmpty() || !personError(mechanical).isEmpty())
        return "電氣及結構欄位各限一人，不能填入名單。";
    if ((electric.isEmpty() && eDone) || (mechanical.isEmpty() && mDone))
        return "未指派負責人，無法標記完成。";
    if (!due.isEmpty() && !QDate::fromString(due, Qt::ISODate).isValid())
        return "截止日期無效。";
    if (!imported.isEmpty() && !QDateTime::fromString(imported, Qt::ISODate).isValid())
        return "匯入時間無效。";
    if (note.size() > 8000 || customer.size() > 512)
        return "客戶名稱或備註過長。";
    return {};
}
QStringList Record::columns() {
    return {"評審單號", "客戶名稱", "指南進度", "電氣負責人", "結構負責人",
            "匯入日期", "截止日期", "流程 ID",  "最近擷取",   "備註"};
}
QString Record::field(const QString &label) const {
    switch (columns().indexOf(label)) {
    case 0:
        return id;
    case 1:
        return customer;
    case 2:
        return state();
    case 3:
        return electric;
    case 4:
        return mechanical;
    case 5:
        return localTime(imported).left(10);
    case 6:
        return due;
    case 7:
        return requestId;
    case 8:
        return localTime(fetched);
    case 9:
        return note;
    default:
        return joinValue(demand.value(label));
    }
}
QJsonObject Record::json() const {
    QJsonObject owners{{"电气负责人", electric}, {"结构负责人", mechanical}, {"电气已完成", eDone},
                       {"结构已完成", mDone},    {"截止日期", due},          {"备注", note}};
    return {{"schema", 1},        {"评审单号", id},       {"requestid", requestId}, {"客户名", customer},
            {"需求信息", demand}, {"评审意见", opinions}, {"导入时间", imported},   {"最近获取", fetched},
            {"指南", owners},     {"revision", revision}, {"变更记录", history}};
}

bool Fields::load(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    auto cfg = QJsonDocument::fromJson(f.readAll()).object();
    roles = cfg["OPINION_FIELDS"].toObject();
    options = cfg["OPTION_LABEL_MAP"].toObject();
    for (auto key : {"EXCLUDED_LABELS", "TRAINING_EXCLUDED_LABELS"})
        for (auto x : cfg[key].toArray())
            excluded.insert(x.toString());
    for (auto x : cfg["PLACEHOLDER_VALUES"].toArray())
        placeholders.insert(x.toString());
    return !roles.isEmpty() && !options.isEmpty() && !excluded.isEmpty() && placeholders.contains("");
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
    if (type != "3" && type != "5")
        return s;
    auto dict = options.value(fid).toObject();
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
        if (data.isEmpty() || map.isEmpty())
            throw QString("缺少 maindata 或 fieldinfomap，請確認 OA 表單權限和格式。");
        auto mark = getField(data, "8752");
        r.id = normalizeId(mark.isObject() ? first(mark.toObject(), {"value", "fieldvalue"}) : plain(mark));
        QSet<QString> skip;
        for (auto it = roles.begin(); it != roles.end(); ++it) {
            auto id = it.value().toString();
            skip.insert(id);
            auto v = value(getField(data, id), map.value(id).toObject(), id);
            r.opinions[it.key()] = valid(v) ? v : QJsonValue("");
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
            if (valid(v)) {
                if (r.demand.contains(label))
                    label += " (" + fid + ")";
                r.demand.insert(label, v);
            }
        }
        r.fetched = clockNow();
    } else {
        if (!obj.contains("评审单号") && !(obj.contains("input") && obj.contains("id")))
            throw QString("無法辨識此 JSON 記錄。");
        if (obj.contains("schema") && obj["schema"].toInt() != 1)
            throw QString("資料版本較新，請先更新程式。");
        r.id = normalizeId(first(obj, {"评审单号", "id"}));
        r.customer = obj.value("客户名").toString();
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
        r.electric = a.value("电气负责人").toString().trimmed();
        r.mechanical = a.value("结构负责人").toString().trimmed();
        r.eDone = a.value("电气已完成").toBool();
        r.mDone = a.value("结构已完成").toBool();
        r.due = a.value("截止日期").toString();
        r.note = a.value("备注").toString();
    }
    if (r.customer.isEmpty())
        r.customer = first(
            r.demand, {"客户", "客户名称", "客户名", "客戶", "客戶名", "客戶名稱", "客户全称", "最终客户"});
    if (!expected.isEmpty() && normalizeId(expected) != r.id)
        throw QString("表單單號與查詢單號不一致，已停止寫入。");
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
        throw QString(matches.isEmpty() ? "沒有唯一符合的流程，請核對單號與查詢權限。"
                                        : "單號對應多個流程，請使用 requestid 查詢。");
    return *matches.constBegin();
}
