#include "oa.h"
#include "endpoints.h"
#include "review.h"
#include "security.h"

namespace {
bool yes(QJsonValue x) {
    return x.toBool() || x.toVariant().toString() == "1" ||
           x.toString().compare("true", Qt::CaseInsensitive) == 0;
}
QByteArray encoded(const QMap<QString, QString> &params) {
    QByteArray out;
    for (auto it = params.begin(); it != params.end(); ++it) {
        if (!out.isEmpty())
            out += '&';
        out += QUrl::toPercentEncoding(it.key()) + "=" + QUrl::toPercentEncoding(it.value());
    }
    return out;
}
} // namespace
QString OaClient::originFor(QString text) {
    QUrl url(text.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !QStringList{"http", "https"}.contains(url.scheme()) ||
        url.hasQuery() || url.hasFragment() || !url.userInfo().isEmpty() ||
        (!url.path().isEmpty() && url.path() != "/" && url.path() != Endpoints::path("home")))
        return {};
    return url.toString(QUrl::RemovePath | QUrl::FullyEncoded);
}
bool ReviewPage::allows(const QUrl &target) const {
    const int port = url.scheme() == "https" ? 443 : 80;
    return url.isValid() && !url.host().isEmpty() && target.isValid() && target.userInfo().isEmpty() &&
           target.scheme() == url.scheme() && target.host() == url.host() && target.port(port) == url.port(port);
}

ReviewPage OaClient::reviewPage(QString requestId) const {
    const auto path = Endpoints::path("reviewPage");
    if (!signedIn || !numericId(requestId) || path.isEmpty())
        return {};
    ReviewPage page;
    page.url = QUrl(origin + path);
    page.url.setFragment("/main/workflow/req?requestid=" + requestId + "&ismonitor=1");
    // Some OA sessions scope authentication cookies to the API rather than the HTML page.
    for (const auto &url : {page.url, QUrl(origin + Endpoints::path("form")),
                            QUrl(origin + Endpoints::path("user"))})
        for (const auto &cookie : net.cookieJar()->cookiesForUrl(url))
            if (!page.cookies.contains(cookie))
                page.cookies << cookie;
    return page;
}
void OaClient::clearSession() {
    net.clearAccessCache();
    net.setCookieJar(new QNetworkCookieJar(&net));
    signedIn = false;
}
void OaClient::logout() {
    cancel();
    clearSession();
    secret.clear();
    account.clear();
    origin.clear();
}
void OaClient::shutdown() {
    // Closing the main window must never open an authentication or failure dialog.
    logged = {};
    failure = {};
    result = {};
    message = {};
    captcha = {};
    logout();
}
void OaClient::cancel() {
    if (!running)
        return;
    if (active) {
        auto reply = active.data();
        active.clear();
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    fail("操作已取消。");
}
void OaClient::fail(QString error) {
    running = false;
    if (authPhase) {
        clearSession();
        secret.clear();
    }
    authPhase = false;
    if (failure) {
        auto cb = std::exchange(failure, {});
        cb(error);
    } else if (logged) {
        auto cb = std::exchange(logged, {});
        cb(error);
    } else if (result) {
        auto cb = std::exchange(result, {});
        cb({}, {}, error);
    }
}
void OaClient::expired() {
    signedIn = false;
    if (failure || retried || authPhase || secret.isEmpty()) {
        clearSession();
        fail("会话已失效，请重新登录。");
        return;
    }
    retried = true;
    if (message)
        message("OA 会话已过期，正在重新登录…");
    authenticate();
}
void OaClient::send(QString path, QMap<QString, QString> params, bool get, Response handler) {
    auto body = encoded(params);
    QNetworkRequest req(
        QUrl(origin + path + (get && !body.isEmpty() ? "?" + QString::fromLatin1(body) : QString())));
    req.setTransferTimeout(30000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setRawHeader("X-Requested-With", "XMLHttpRequest");
    req.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like "
                                   "Gecko) Chrome/132.0.0.0 Safari/537.36");
    req.setRawHeader("Referer", (origin + (authPhase ? "/" : Endpoints::path("home"))).toUtf8());
    if (!get)
        req.setRawHeader("Content-Type", "application/x-www-form-urlencoded; charset=utf-8");
    auto reply = get ? net.get(req) : net.post(req, body);
    active = reply;
    connect(reply, &QNetworkReply::readyRead, this, [reply] {
        if (reply->bytesAvailable() > 24 * 1024 * 1024) {
            reply->setProperty("large", true);
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, handler, path] {
        active.clear();
        reply->deleteLater();
        int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        auto data = reply->readAll();
        if (reply->property("large").toBool() || data.size() > 24 * 1024 * 1024) {
            fail("响应超过 24 MB。");
            return;
        }
        if (!authPhase &&
            (status == 401 || status == 419 ||
             (status >= 300 && status < 400 && reply->rawHeader("Location").toLower().contains("login")))) {
            expired();
            return;
        }
        if (status == 403) {
            fail("OA 拒绝访问，请确认此账号有流程监控和表单权限。");
            return;
        }
        if (status >= 300 && status < 400) {
            fail("OA 要求跳转，请确认填写的是正式登录站点根地址。");
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            if (result && !authPhase && reply->error() == QNetworkReply::TimeoutError && !keyRetried) {
                keyRetried = true;
                lookup();
                return;
            }
            if (path.contains('?')) {
                fail("附件下载失败，请检查访问权限并刷新表单。");
                return;
            }
            fail(QString("%1 请求失败（%2）")
                     .arg(path.section('/', -1),
                          status ? "HTTP " + QString::number(status) : reply->errorString()));
            return;
        }
        try {
            handler(data);
        } catch (const QString &e) {
            fail(e);
        }
    });
}
void OaClient::json(QString path, QMap<QString, QString> params, bool get, JsonCallback handler) {
    send(path, params, get, [this, handler, path](QByteArray bytes) {
        if (bytes.startsWith("\xef\xbb\xbf"))
            bytes.remove(0, 3);
        auto doc = QJsonDocument::fromJson(bytes);
        QJsonValue v;
        if (doc.isObject())
            v = doc.object();
        else if (doc.isArray())
            v = doc.array();
        else {
            auto single = QJsonDocument::fromJson("[" + bytes + "]").array();
            if (single.size() == 1 && single.at(0).isString())
                v = single.at(0);
            else {
                auto prefix = bytes.left(4096).toLower();
                if (!authPhase && prefix.contains("<") &&
                    (prefix.contains("login") || prefix.contains("登录"))) {
                    expired();
                    return;
                }
                fail(path.section('/', -1) + " 未返回 JSON，请核对站点和登录方式。");
                return;
            }
        }
        if (!authPhase) {
            auto o = v.toObject();
            auto msg = v.isString() ? v.toString() : first(o, {"msg", "message", "error"});
            if ((o.contains("loginstatus") && !yes(o.value("loginstatus"))) ||
                o.value("status").toInt() == 401 ||
                msg.contains(QRegularExpression("未登录|未登錄|重新登[录入]|登录失效|未操作时间过久|session.*("
                                                "expired|timeout)|not logged in|未登入|登錄超時",
                                                QRegularExpression::CaseInsensitiveOption))) {
                expired();
                return;
            }
            if (msg.contains("超时") || msg.contains("逾時")) {
                if (result && !keyRetried && !numericId(query)) {
                    keyRetried = true;
                    lookup();
                    return;
                }
                expired();
                return;
            }
        }
        handler(v);
    });
}
void OaClient::login(QString site, QString user, QString pass, bool save, Done finished) {
    if (running) {
        finished("请先等目前操作完成。");
        return;
    }
    if (originFor(site).isEmpty() || user.trimmed().isEmpty() || pass.isEmpty()) {
        finished("请输入完整的 OA 根地址、账号与密码。");
        return;
    }
    origin = originFor(site);
    account = user.trimmed();
    secret = pass;
    remember = save;
    logged = std::move(finished);
    running = true;
    authenticate();
}
void OaClient::authenticate() {
    clearSession();
    authPhase = true;
    json(Endpoints::path("login"), {{"loginid", account}, {"langid", "7"}}, false, [this](QJsonValue v) {
        auto setting = v.toObject().value("loginSetting").toObject();
        if (setting.isEmpty())
            throw QString("缺少 loginSetting，请确认此站点支持账号和密码登录。");
        if (yes(setting.value("hasValidateCode")))
            challenge(setting);
        else
            submit(setting, {});
    });
}
void OaClient::challenge(QJsonObject setting) {
    auto key = setting.value("validateCodeKey").toString();
    if (key.isEmpty())
        throw QString("缺少验证码标识码。");
    send(Endpoints::path("challenge"), {{"seriesnum_", "1"}, {"validateCodeKey", key}}, true,
         [this, setting](QByteArray img) {
             if (!captcha || img.isEmpty() || img.size() > 2 * 1024 * 1024)
                 throw QString("验证码图片无效。");
             auto code = captcha(img);
             if (!running)
                 return;
             if (code == "\n") {
                 challenge(setting);
                 return;
             }
             if (code.trimmed().isEmpty())
                 throw QString("已取消验证码登录。");
             submit(setting, code.trimmed());
         });
}
void OaClient::submit(QJsonObject setting, QString code) {
    bool rsa = yes(setting.value("openRSA"));
    auto perform = [this, setting, code, rsa](QJsonValue info) {
        auto pub = info.toObject();
        QString loginId = rsa ? Security::encrypt(account, pub) : account;
        QString password = rsa ? Security::encrypt(secret, pub) : secret;
        json(Endpoints::path("check"),
             {{"islanguid", "7"},
              {"loginid", loginId},
              {"userpassword", password},
              {"dynamicPassword", ""},
              {"tokenAuthKey", ""},
              {"validatecode", code},
              {"validateCodeKey", setting.value("validateCodeKey").toString()},
              {"logintype", "1"},
              {"messages", ""},
              {"isie", "false"},
              {"appid", ""},
              {"service", ""},
              {"isRememberPassword", "false"}},
             false, [this](QJsonValue v) {
                 if (!yes(v.toObject().value("loginstatus")))
                     throw QString("登录未通过，请检查账号和密码、验证码或是否需要额外验证。");
                 authPhase = false;
                 signedIn = true;
                 if (logged) {
                     bool saved =
                         remember ? Security::save(origin, account, secret) : Security::forget(origin, account);
                     running = false;
                     auto cb = std::exchange(logged, {});
                     cb({});
                     if (!saved && message)
                         message("登录成功，但未能更新 Windows 凭据管理器，请检查本机设置。");
                 } else
                     lookup();
             });
    };
    if (rsa)
        json(Endpoints::path("rsa"), {{"ts", QString::number(QDateTime::currentMSecsSinceEpoch())}}, true,
             perform);
    else
        perform({});
}
void OaClient::fetch(QString input, Result cb) {
    if (running || !signedIn) {
        cb({}, {}, "请先登录 OA。");
        return;
    }
    query = normalizeId(input);
    if (query.isEmpty()) {
        cb({}, {}, "请输入单号。");
        return;
    }
    result = std::move(cb);
    running = true;
    retried = false;
    keyRetried = false;
    lookup();
}
void OaClient::lookup() {
    if (numericId(query)) {
        load(query);
        return;
    }
    json(Endpoints::path("monitor"),
         {{"fromwhere", "monitor"},
          {"workcode", query},
          {"creatertype", "0"},
          {"gdzt", "0"},
          {"createdateselect", "0"}},
         false, [this](QJsonValue v) {
             auto obj = v.toObject();
             auto key = obj.value("sessionkey").toString();
             if (key.isEmpty())
                 key = obj.value("data").toObject().value("sessionkey").toString();
             if (key.isEmpty())
                 throw QString("无法取得查询标识码，请确认流程监控权限。");
             json(Endpoints::path("table"),
                  {{"dataKey", key}, {"current", "1"}, {"sortParams", "[]"}, {"sessionkey", key}}, false,
                  [this](QJsonValue rows) { load(lookupId(rows, query)); });
         });
}
void OaClient::load(QString id) {
    json(Endpoints::path("form"), {{"requestid", id}, {"ismonitor", "1"}}, false, [this, id](QJsonValue v) {
        auto obj = v.toObject();
        if (!obj.contains("maindata") && !obj.value("data").toObject().contains("maindata"))
            throw QString("没有表单主数据，请确认权限、流程 ID 或站点版本。");
        running = false;
        auto cb = std::exchange(result, {});
        cb(obj, id, {});
    });
}

bool OaClient::beginRead(Done onError) {
    if (!signedIn || running) {
        onError("请先登录 OA 并等待其他操作完成。");
        return false;
    }
    running = true;
    failure = std::move(onError);
    return true;
}
void OaClient::endRead() {
    running = false;
    failure = {};
}

void OaClient::profile(std::function<void(QString, QString, QString)> cb) {
    if (!beginRead([cb](QString error) { cb({}, {}, error); }))
        return;
    json(Endpoints::path("user"), {}, true, [this, cb](QJsonValue v) {
        const auto obj = v.toObject();
        auto name = plain(obj.value("loginid")), id = plain(obj.value("userid"));
        if (!yes(obj.value("status")) || name.isEmpty() || !personError(name).isEmpty() || !numericId(id))
            throw QString("无法获取 OA 姓名和用户 ID，请检查个人信息接口。");
        endRead();
        cb(name, id, {});
    });
}
void OaClient::department(PeopleResult cb) {
    if (!beginRead([cb](QString error) { cb({}, error); }))
        return;
    json(Endpoints::path("search"),
         {{"departmentid", "560"},
          {"tabkey", "default_3"},
          {"showAllLevel", "1"},
          {"virtualtype", ""},
          {"resourcename", ""},
          {"manager", ""},
          {"subcompany", ""},
          {"department", ""},
          {"telephone", ""},
          {"mobile", ""},
          {"mobilecall", ""},
          {"jobtitle", ""}},
         false, [this, cb](QJsonValue v) {
             auto key = v.toObject().value("sessionkey").toString();
             if (key.isEmpty())
                 throw QString("未收到人员查询标识，请检查产品部访问权限。");
             readPage(key, 1, {}, cb);
         });
}
void OaClient::readPage(QString key, int page, People people, PeopleResult cb) {
    json(Endpoints::path("table"), {{"dataKey", key}, {"current", QString::number(page)}, {"sortParams", "[]"}},
         false, [this, key, page, people, cb](QJsonValue v) mutable {
             auto obj = v.toObject();
             if (!obj.value("datas").isArray() || (obj.contains("status") && !yes(obj.value("status"))))
                 throw QString("人员列表返回格式无效。");
             const auto rows = obj.value("datas").toArray();
             auto before = people.size();
             for (auto item : rows) {
                 auto row = item.toObject();
                 auto id = plain(row.value("id")), name = plain(row.value("lastname"));
                 if (numericId(id) && !id.startsWith('0') && !name.isEmpty() && personError(name).isEmpty())
                     people.insert(id, name);
             }
             int size = obj.value("pageSize").toVariant().toInt();
             auto total = obj.value("total").toVariant().toInt();
             if (!rows.isEmpty() && people.size() == before)
                 throw QString("人员列表无有效新增 ID 或返回了重复页面。");
             if ((total > people.size()) || (!total && size > 0 && rows.size() >= size)) {
                 if (page >= 100 || rows.isEmpty())
                     throw QString("人员分页异常，未更改本机名单。");
                 readPage(key, page + 1, people, cb);
                 return;
             }
             endRead();
             cb(people, {});
         });
}

void OaClient::attachment(QString link, Download cb) {
    if (!beginRead([cb](QString e) { cb({}, e); }))
        return;
    const auto path = Endpoints::path("download");
    // Do not forward cookies or authorization parameters to another origin.
    const auto url = QUrl(origin).resolved(QUrl(link, QUrl::StrictMode));
    if (!url.isValid() || path.isEmpty() || url.path() != path || !url.hasQuery() || url.hasFragment() ||
        url.toString(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::FullyEncoded) != origin) {
        fail("附件下载地址缺失或不符合当前 OA 站点和下载路径。请更新评审 或检查接口维护。");
        return;
    }
    send(path + "?" + url.query(QUrl::FullyEncoded), {}, true, [this, cb](QByteArray data) {
        auto start = data.left(256).trimmed().toLower();
        if (data.isEmpty() || start.startsWith("<html") || start.startsWith("<!doctype") ||
            start.startsWith("{"))
            throw QString("OA 未返回附件，请检查登录状态或附件权限。");
        endRead();
        cb(data, {});
    });
}
