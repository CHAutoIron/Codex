#include "review.h"

namespace {
QJsonObject mainData(QJsonObject form) {
    if (form.contains("data") && !form.contains("maindata"))
        form = form.value("data").toObject();
    return form.value("maindata").toObject();
}
QJsonArray files(QJsonValue field) {
    return field.toObject().value("specialobj").toObject().value("filedatas").toArray();
}
} // namespace

// Only stable, non-authorizing metadata belongs in the workspace.
QList<Attachment> Attachment::fromForm(QJsonObject obj) {
    const auto data = mainData(obj);
    QList<Attachment> list;
    for (auto it = data.begin(); it != data.end(); ++it) {
        for (auto entry : files(it.value())) {
            auto f = entry.toObject();
            auto name = plain(f.value("filename")), id = first(f, {"imagefileid", "imagefileId"});
            if (!name.isEmpty())
                list.append({name, plain(f.value("filesize")), numericId(id) ? id : QString(), it.key()});
        }
    }
    return list;
}

QString Attachment::downloadLink(QJsonObject obj, const Attachment &file) {
    const auto data = mainData(obj);
    QStringList matches;
    for (auto entry : files(data.value(file.field))) {
        auto f = entry.toObject();
        if (plain(f.value("filename")) == file.name &&
            (file.imageId.isEmpty() || first(f, {"imagefileid", "imagefileId"}) == file.imageId))
            matches << f.value("loadlink").toString();
    }
    return matches.size() == 1 ? matches.first() : QString();
}
