#include "workbook.h"
#include <zlib.h>

namespace {
// Read only named OOXML parts in memory. Never extract archive paths to disk.
class Archive {
    const QByteArray &bytes;
    QHash<QString, qsizetype> entries;
    quint64 budget = 64 * 1024 * 1024;
    static void require(bool ok) {
        if (!ok)
            throw QString("XLSX 文件损坏、加密或格式不受支持，请重新导出。");
    }
    template <class T> T number(qsizetype pos) const {
        require(pos >= 0 && pos + qsizetype(sizeof(T)) <= bytes.size());
        return qFromLittleEndian<T>(bytes.constData() + pos);
    }

  public:
    Archive(const QByteArray &b) : bytes(b) {
        auto end = b.lastIndexOf("PK\x05\x06");
        if (end < 0)
            throw QString("XLSX 文件不完整，找不到压缩包的结束标记。请等待下载完成后重试。");
        require(end >= 0 && end + 22 + number<quint16>(end + 20) == b.size());
        qsizetype p = number<quint32>(end + 16);
        int count = number<quint16>(end + 10);
        require(count <= 4096);
        for (int i = 0; i < count; ++i) {
            require(p + 46 <= end && number<quint32>(p) == 0x02014b50);
            auto len = number<quint16>(p + 28);
            auto next = p + 46 + len + number<quint16>(p + 30) + number<quint16>(p + 32);
            require(next <= end);
            entries.insert(QString::fromUtf8(bytes.constData() + p + 46, len), p);
            p = next;
        }
    }
    bool hasWorkbook() const {
        return entries.contains("xl/workbook.xml");
    }
    QByteArray part(QString path, bool optional = false) {
        if (!entries.contains(path) && optional)
            return {};
        auto p = entries.value(path, -1);
        require(p >= 0 && !(number<quint16>(p + 8) & 1));
        auto method = number<quint16>(p + 10);
        auto packed = number<quint32>(p + 20), size = number<quint32>(p + 24);
        qsizetype start = number<quint32>(p + 42);
        require(number<quint32>(start) == 0x04034b50);
        start += 30 + number<quint16>(start + 26) + number<quint16>(start + 28);
        require(size <= budget && start + packed <= bytes.size());
        budget -= size;
        QByteArray out;
        if (method == 0) {
            require(packed == size);
            out = bytes.mid(start, size);
        } else {
            require(method == 8);
            out.resize(size);
            z_stream stream{};
            stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(bytes.constData() + start));
            stream.avail_in = packed;
            stream.next_out = reinterpret_cast<Bytef *>(out.data());
            stream.avail_out = size;
            require(inflateInit2(&stream, -MAX_WBITS) == Z_OK);
            auto code = inflate(&stream, Z_FINISH);
            inflateEnd(&stream);
            require(code == Z_STREAM_END && stream.total_out == size);
        }
        require(crc32(0, reinterpret_cast<const Bytef *>(out.constData()), size) == number<quint32>(p + 16));
        return out;
    }
};

bool next(QXmlStreamReader &xml) {
    auto token = xml.readNext();
    if (xml.hasError() || token == QXmlStreamReader::DTD)
        throw QString("无法解析 XLSX 内部数据。");
    return !xml.atEnd();
}
QStringList strings(const QByteArray &part) {
    QStringList result;
    if (part.isEmpty())
        return result;
    QXmlStreamReader x(part);
    while (next(x)) {
        if (!x.isStartElement())
            continue;
        if (x.name() == u"si")
            result.append(QString());
        if (x.name() == u"t" && !result.isEmpty())
            result.last() += x.readElementText();
    }
    return result;
}
QString sheetPath(Archive &zip, Sheet &source, bool &base1904) {
    QXmlStreamReader x(zip.part("xl/workbook.xml"));
    QString id;
    while (next(x)) {
        if (!x.isStartElement())
            continue;
        auto attrs = x.attributes();
        if (x.name() == u"workbookPr")
            base1904 = attrs.value("date1904") == u"1" || attrs.value("date1904") == u"true";
        if (x.name() != u"sheet")
            continue;
        auto name = attrs.value("name").toString().trimmed();
        auto kind = name == "硬件"                      ? Sheet::Orders
                    : name == "需升级指南明细-工艺更新" ? Sheet::Production
                                                        : Sheet::Auto;
        if (kind == Sheet::Auto || (source != Sheet::Auto && kind != source))
            continue;
        for (const auto &a : attrs)
            if (a.name() == u"id")
                id = a.value().toString();
        source = kind;
        break;
    }
    if (id.isEmpty()) {
        if (source == Sheet::Orders)
            throw QString("建单明细中找不到“硬件”工作表，请确认订单链接没有指向生产问题表。");
        if (source == Sheet::Production)
            throw QString("生产问题表中找不到“需升级指南明细-工艺更新”工作表，请检查导出链接。");
        throw QString("找不到指定工作表，请核对“硬件”或“需升级指南明细-工艺更新”名称。");
    }
    QXmlStreamReader rel(zip.part("xl/_rels/workbook.xml.rels"));
    while (next(rel)) {
        if (!rel.isStartElement() || rel.attributes().value("Id") != id)
            continue;
        QString path = rel.attributes().value("Target").toString();
        if (path.startsWith('/'))
            path.remove(0, 1);
        else
            path.prepend("xl/");
        if (path.startsWith("xl/worksheets/") && !path.contains(".."))
            return path;
    }
    throw QString("工作表关联信息不完整。");
}
QString readCell(QXmlStreamReader &x, const QStringList &shared) {
    QString type = x.attributes().value("t").toString(), value;
    while (next(x) && !(x.isEndElement() && x.name() == u"c"))
        if (x.isStartElement() && (x.name() == u"v" || x.name() == u"t"))
            value += x.readElementText();
    if (type == "s" && !value.isEmpty()) {
        bool ok;
        int index = value.toInt(&ok);
        if (!ok || index < 0 || index >= shared.size())
            throw QString("工作表的文本索引无效。");
        value = shared.at(index);
    }
    return type == "e" ? QString() : value.trimmed();
}
QString dateText(QString s, bool base1904) {
    bool ok;
    double n = s.toDouble(&ok);
    if (ok && n > 0 && n < 100000)
        return (base1904 ? QDate(1904, 1, 1) : QDate(1899, 12, 30)).addDays(qint64(n)).toString(Qt::ISODate);
    for (auto fmt : {"yyyy-M-d", "yyyy/M/d", "yyyy.MM.dd", "yyyyMMdd"}) {
        auto d = QDate::fromString(s.section(' ', 0, 0).section('T', 0, 0), fmt);
        if (d.isValid())
            return d.toString(Qt::ISODate);
    }
    return s;
}
Record convert(const QMap<QString, QString> &values, Sheet source) {
    Record r;
    const bool production = source == Sheet::Production;
    if (production) {
        QString order = normalizeId(values.value("生产订单号")), serial = normalizeId(values.value("序列号"));
        if (order.isEmpty() || serial.isEmpty())
            throw QString("缺少生产订单号或序列号。");
        r.id = "SCWT-" + order + "-" + serial;
        for (auto it = values.begin(); it != values.end(); ++it)
            r.demand.insert(it.key(), it.value());
        r.customer = values.value("订单备注");
        r.electric = ownersOf(values.value("电气责任人")).join("、");
        r.mechanical = ownersOf(values.value("结构责任人")).join("、");
        if (values.value("是否已升级指南") == "是") {
            r.eDone = !r.electric.isEmpty();
            r.mDone = !r.mechanical.isEmpty();
        }
    } else {
        r.id = normalizeId(values.value("技术要求"));
        static const QRegularExpression id(R"(^[A-Z0-9]+(?:[-._][A-Z0-9]+)+$)");
        if (!id.match(r.id).hasMatch() || r.id.startsWith("SCWT-"))
            throw QString("技术要求列没有有效评审号。");
        r.customer = values.value("客户名称");
        for (auto it = values.begin(); it != values.end(); ++it)
            r.order.insert(it.key(), it.value());
    }
    const auto due = values.value(production ? "要求完成时间" : "指南最晚下发日期");
    if (QDate::fromString(due, Qt::ISODate).isValid())
        r.due = due;
    if (auto error = r.validate(); !error.isEmpty())
        throw error;
    return r;
}
void appendRow(Workbook &out, int row, QMap<QString, QString> &values, Sheet source, bool managerColumn) {
    if (values.isEmpty())
        return;
    if (out.rows.size() + out.issues.size() >= 20000)
        throw QString("单次最多读取 20000 行。");
    // The production sheet requires this column. A blank cell clears an outdated review reference.
    if (source == Sheet::Production && !values.contains("评审信息"))
        values.insert("评审信息", "");
    if (managerColumn && !values.contains("业务经理"))
        values.insert("业务经理", "");
    try {
        out.rows.append({row, convert(values, source)});
    } catch (const QString &e) {
        out.issues << QString("第 %1 行  %2").arg(row).arg(e);
    }
}

qsizetype prefixLength(const QByteArray &data) {
    qsizetype n = data.startsWith("\xef\xbb\xbf") ? 3 : 0;
    while (n < data.size() && n < 256 && QByteArrayView(" \t\r\n").contains(data.at(n)))
        ++n;
    return n;
}
} // namespace

// Local imports and downloads use the same checks. Never display server HTML, tokens or raw cell contents.
QString Workbook::contentProblem(const QByteArray &bytes) {
    if (bytes.size() > maxBytes)
        return "表格超过 32 MB，请分批导入。";
    const auto header = bytes.mid(prefixLength(bytes), 65536);
    if (header.startsWith("PK\x03\x04"))
        return {};
    const auto size = QString("文件大小 %1 字节。\n").arg(bytes.size());
    if (header.trimmed().isEmpty())
        return size + "文件为空，请等待下载完成或重新导出。";
    if (header.startsWith(QByteArray::fromHex("d0cf11e0a1b11ae1")))
        return size + "检测到旧版 Excel 格式或受保护的 Office 文件。若文件受企业加密保护，请联系 IT 核实 AIOA "
                      "的受控读取权限。";
    if (header.startsWith("PK"))
        return size + "压缩包为空或不完整，请重新导出 XLSX。";
    if (header.startsWith('<')) {
        if (header.left(4096).toLower().contains("urn:schemas-microsoft-com:office:spreadsheet"))
            return size + "检测到 Excel XML 表格，请在 Excel/WPS 中另存为 Excel 工作簿（*.xlsx）。";
        return size + "文件内容是网页或 XML。请确认已登录群晖，使用表格中的导出功能下载 Excel 工作簿。";
    }
    if (header.startsWith('{') || header.startsWith('[')) {
        auto obj = QJsonDocument::fromJson(header).object();
        auto code = obj["error"].toObject()["code"].toVariant().toInt();
        if (code == 106 || code == 107 || code == 119)
            return size + QString("群晖错误 %1，登录会话可能已过期。请重新登录后导出。").arg(code);
        if (code)
            return size + QString("群晖导出失败（错误 %1），请检查文件权限和导出链接。").arg(code);
        return size + "文件内容是 JSON 接口响应，请从群晖重新导出工作簿。";
    }
    if (header.startsWith("%PDF-"))
        return size + "文件为 PDF，请在源表中选择导出 Excel 工作簿。";
    return size + "没有识别到标准 XLSX 文件头。请核对文件格式和访问权限。若文件受企业加密保护，请联系 IT 核实 "
                  "AIOA 的受控读取权限。";
}

Workbook Workbook::read(const QByteArray &bytes, Sheet source) {
    if (auto problem = contentProblem(bytes); !problem.isEmpty())
        throw problem;
    const auto normalized = bytes.mid(prefixLength(bytes));
    Archive zip(normalized);
    if (!zip.hasWorkbook())
        throw QString("压缩包内没有 Excel 工作簿，请核对导出格式。");
    bool base1904 = false;
    auto path = sheetPath(zip, source, base1904);
    auto shared = strings(zip.part("xl/sharedStrings.xml", true));
    QXmlStreamReader x(zip.part(path));
    QHash<QString, QString> headers;
    QMap<QString, QString> values;
    Workbook out;
    int row = 0;
    bool hasBusinessManager = false;
    qsizetype textSize = 0;
    static const QRegularExpression spaces(R"(\s+)"), col(R"(^[A-Z]{1,3})");
    while (next(x)) {
        if (x.isStartElement() && x.name() == u"row") {
            row = x.attributes().value("r").toInt();
            values.clear();
        } else if (x.isStartElement() && x.name() == u"c" && row >= 2) {
            QString key = col.match(x.attributes().value("r").toString()).captured();
            auto s = readCell(x, shared);
            if (s.isEmpty() || key.isEmpty())
                continue;
            textSize += s.size();
            if (textSize > 16000000 || s.size() > 32767)
                throw QString("工作表内容过大，请分批导入。");
            if (row == 2)
                headers.insert(key, s.remove(spaces));
            else if (headers.contains(key)) {
                auto title = headers.value(key);
                if (title.endsWith("日期") || title.endsWith("时间"))
                    s = dateText(s, base1904);
                values.insert(title, s);
            }
        } else if (x.isEndElement() && x.name() == u"row") {
            if (row == 2) {
                hasBusinessManager = source == Sheet::Orders && headers.values().contains("业务经理");
                const QStringList required = source == Sheet::Orders
                                                 ? QStringList{"技术要求", "客户名称"}
                                                 : QStringList{"生产订单号", "序列号", "评审信息"};
                for (const auto &name : required)
                    if (!headers.values().contains(name))
                        throw QString("第二行缺少列“%1”，请核对表格版本。").arg(name);
            }
            if (row > 2)
                appendRow(out, row, values, source, hasBusinessManager);
        }
    }
    if (headers.isEmpty())
        throw QString("工作表第二行未找到标题。");
    return out;
}

// Excel/WPS plain-text ranges are tab-delimited. Quoted cells can contain tabs, newlines and doubled quotes.
Workbook Workbook::fromCells(const QString &text) {
    if (text.size() > 16000000)
        throw QString("粘贴内容过大，请分批导入。");
    Workbook out;
    QStringList headers, cells;
    Sheet source = Sheet::Auto;
    int row = 1;
    bool manager = false;
    auto finishRow = [&] {
        ++row;
        if (cells.size() > 1024 || row > 20002)
            throw QString("复制区域过大，请仅选择数据区域，最多 20000 条记录。");
        if (headers.isEmpty()) {
            static const QRegularExpression spaces(R"(\s+)");
            QSet<QString> seen;
            for (auto name : std::as_const(cells)) {
                name.remove(spaces);
                if (!name.isEmpty() && seen.contains(name))
                    throw QString("表头存在重复列，请从工作表第 2 行开始复制完整数据区域。");
                seen.insert(name);
                headers << name;
            }
            const bool orders = seen.contains("技术要求") && seen.contains("客户名称");
            const bool production =
                seen.contains("生产订单号") && seen.contains("序列号") && seen.contains("评审信息");
            if (orders == production)
                throw QString(
                    "无法识别表头。请从“硬件”或“需升级指南明细-工艺更新”的第 2 行开始复制，包含表头和数据。");
            source = orders ? Sheet::Orders : Sheet::Production;
            manager = orders && seen.contains("业务经理");
        } else {
            if (cells.size() != headers.size() && !(cells.size() == 1 && cells.first().isEmpty()))
                throw QString("第 %1 行列数与表头不一致，请复制连续的完整区域。").arg(row);
            QMap<QString, QString> values;
            for (qsizetype col = 0; col < cells.size(); ++col) {
                const auto &title = headers.at(col);
                auto value = cells.at(col).trimmed();
                if (title.isEmpty() || value.isEmpty())
                    continue;
                if (title.endsWith("日期") || title.endsWith("时间"))
                    value = dateText(value, false);
                values.insert(title, value);
            }
            appendRow(out, row, values, source, manager);
        }
        cells.clear();
    };
    QString cell;
    bool quoted = false, closed = false;
    for (qsizetype i = 0; i < text.size(); ++i) {
        QChar c = text.at(i);
        if (quoted) {
            if (c == '"') {
                if (i + 1 < text.size() && text.at(i + 1) == '"') {
                    cell += '"';
                    ++i;
                } else {
                    quoted = false;
                    closed = true;
                }
            } else
                cell += c;
        } else if (c == '\t' || c == '\r' || c == '\n') {
            cells << cell;
            cell.clear();
            closed = false;
            if (cells.size() > 1024)
                throw QString("复制的列数太多，请仅选择数据区域。");
            if (c != '\t') {
                if (c == '\r' && i + 1 < text.size() && text.at(i + 1) == '\n')
                    ++i;
                finishRow();
            }
        } else if (closed)
            throw QString("引号后的单元格分隔符不正确，请重新复制数据区域。");
        else if (cell.isEmpty() && c == '"')
            quoted = true;
        else
            cell += c;
        if (cell.size() > 32767)
            throw QString("粘贴的单元格内容过长，请检查复制区域。");
    }
    if (quoted)
        throw QString("复制内容不完整，存在未闭合的引号。");
    if (!cells.isEmpty() || !cell.isEmpty() || closed) {
        cells << cell;
        finishRow();
    }
    if (out.rows.isEmpty())
        throw out.issues.isEmpty() ? QString("请同时复制第 2 行表头和下方的数据。") : out.issues.first();
    return out;
}
