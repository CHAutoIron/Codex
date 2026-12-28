#include "endpoints.h"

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
                                   {"reviewPage", "评审网页", "/spa/workflow/static4form/index.html"},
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

QString requestId(QString input) {
    QUrl u(input);
    if (!u.isValid() || (u.scheme() != "http" && u.scheme() != "https"))
        return {};
    auto query = u.hasFragment() ? QUrlQuery(u.fragment().section('?', 1)) : QUrlQuery(u);
    return query.queryItemValue("requestid");
}
} // namespace Endpoints
