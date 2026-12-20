#include "endpoints.h"
#include "security.h"

namespace Endpoints {
const QList<Route> &routes() {
    static const QList<Route> list{{"home", "OA 首页", "/wui/index.html"},
                                   {"login", "登录设置", "/api/hrm/login/getLoginForm"},
                                   {"challenge", "验证码图片", "/weaver/weaver.file.MakeValidateCode"},
                                   {"rsa", "登录公钥", "/rsa/weaver.rsa.GetRsaInfo"},
                                   {"check", "验证登录", "/api/hrm/login/checkLogin"},
                                   {"user", "个人信息", "/api/ec/dev/app/getUserInfo"},
                                   {"search", "产品部人员查询", "/api/hrm/search/getHrmSearchResult"},
                                   {"monitor", "流程查询", "/api/workflow/monitor/getSessionkey"},
                                   {"table", "人员与流程列表", "/api/ec/dev/table/datas"},
                                   {"form", "表单与附件清单", "/api/workflow/reqform/loadForm"},
                                   {"download", "附件下载", "/weaver/weaver.file.FileDownload"}};
    return list;
}
bool validPath(QString path) {
    static const QRegularExpression api(
        R"(\A/(?:[a-zA-Z0-9_-][a-zA-Z0-9_.-]*/)*[a-zA-Z0-9_-][a-zA-Z0-9_.-]*\z)");
    return api.match(path).hasMatch();
}
QString path(QString key) {
    for (const auto &route : routes()) {
        if (route.key != key)
            continue;
        auto value = QSettings().value("routes/" + key, route.path).toString();
        return validPath(value) ? value : QString();
    }
    return {};
}
QString site() {
    return QSettings().value("oa/site", qEnvironmentVariable("OA_BASE_URL")).toString();
}
QString defaultWorkspace() {
    return QStringLiteral(
        "//192.168.2.36/产品开发中心/电机产品线/A_9产品支持组工作记录/3 售中工作/绕线组工作目录");
}

// Compatibility with locally unpacked V0.4.2.1 settings. The unified installer ships no secrets.
QString defaultAddress(QString key) {
    QFile file(QCoreApplication::applicationDirPath() + "/AIOA-exports.private.json");
    if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > 32768)
        return {};
    const auto obj = QJsonDocument::fromJson(file.readAll()).object();
    return obj.value(key).toString().trimmed();
}
static QHash<QString, QString> session;
QString address(QString key) {
    if (session.contains(key))
        return session.value(key);
    auto saved = Security::read("AIOA-XLSX", key);
    if (!saved.isEmpty())
        return saved;
    auto env = qEnvironmentVariable(key == "orders" ? "AIOA_ORDERS_URL" : "AIOA_PRODUCTION_URL");
    return env.isEmpty() ? defaultAddress(key) : env;
}
bool setAddress(QString key, QString url) {
    session[key] = url;
#ifdef Q_OS_WIN
    return url.isEmpty() ? Security::forget("AIOA-XLSX", key) : Security::save("AIOA-XLSX", key, url);
#else
    return true;
#endif
}
QString requestId(QString input) {
    QUrl u(input);
    if (!u.isValid() || (u.scheme() != "http" && u.scheme() != "https"))
        return {};
    auto query = u.hasFragment() ? QUrlQuery(u.fragment().section('?', 1)) : QUrlQuery(u);
    return query.queryItemValue("requestid");
}
} // namespace Endpoints
