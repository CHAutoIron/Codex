#include "oa.h"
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
        (!url.path().isEmpty() && url.path() != "/"))
        return {};
    return url.toString(QUrl::RemovePath | QUrl::FullyEncoded);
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
    if (logged) {
        auto cb = std::exchange(logged, {});
        cb(error);
    } else if (result) {
        auto cb = std::exchange(result, {});
        cb({}, {}, error);
    }
}
void OaClient::expired() {
    signedIn = false;
    if (retried || authPhase || secret.isEmpty()) {
        clearSession();
        fail("工作階段已失效，請重新登入。");
        return;
    }
    retried = true;
    if (message)
        message("OA 工作階段已過期，正在重新登入…");
    authenticate();
}
void OaClient::send(QString path, QMap<QString, QString> params, bool get, Response handler) {
    auto body = encoded(params);
    QNetworkRequest req(QUrl(origin + path + (get ? "?" + QString::fromLatin1(body) : QString())));
    req.setTransferTimeout(30000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setRawHeader("X-Requested-With", "XMLHttpRequest");
    req.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like "
                                   "Gecko) Chrome/132.0.0.0 Safari/537.36");
    req.setRawHeader("Referer", (origin + (authPhase ? "/" : "/wui/index.html")).toUtf8());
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
            fail("回應超過 24 MB。");
            return;
        }
        if (!authPhase &&
            (status == 401 || status == 419 ||
             (status >= 300 && status < 400 && reply->rawHeader("Location").toLower().contains("login")))) {
            expired();
            return;
        }
        if (status == 403) {
            fail("OA 拒絕存取，請確認此帳號有流程監控和表單權限。");
            return;
        }
        if (status >= 300 && status < 400) {
            fail("OA 要求跳轉，請確認填寫的是正式登入站台根網址。");
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            if (!authPhase && reply->error() == QNetworkReply::TimeoutError && !keyRetried) {
                keyRetried = true;
                lookup();
                return;
            }
            fail(QString("%1 請求失敗（%2）")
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
                fail(path.section('/', -1) + " 未回傳 JSON，請核對站台和登入方式。");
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
                if (!keyRetried && !numericId(query)) {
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
        finished("請先等目前操作完成。");
        return;
    }
    if (originFor(site).isEmpty() || user.trimmed().isEmpty() || pass.isEmpty()) {
        finished("請輸入完整的 OA 根網址、帳號與密碼。");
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
    json("/api/hrm/login/getLoginForm", {{"loginid", account}, {"langid", "7"}}, false, [this](QJsonValue v) {
        auto setting = v.toObject().value("loginSetting").toObject();
        if (setting.isEmpty())
            throw QString("缺少 loginSetting，請確認此站台支援帳密登入。");
        if (yes(setting.value("hasValidateCode")))
            challenge(setting);
        else
            submit(setting, {});
    });
}
void OaClient::challenge(QJsonObject setting) {
    auto key = setting.value("validateCodeKey").toString();
    if (key.isEmpty())
        throw QString("缺少驗證碼識別碼。");
    send("/weaver/weaver.file.MakeValidateCode", {{"seriesnum_", "1"}, {"validateCodeKey", key}}, true,
         [this, setting](QByteArray img) {
             if (!captcha || img.isEmpty() || img.size() > 2 * 1024 * 1024)
                 throw QString("驗證碼圖片無效。");
             auto code = captcha(img);
             if (!running)
                 return;
             if (code == "\n") {
                 challenge(setting);
                 return;
             }
             if (code.trimmed().isEmpty())
                 throw QString("已取消驗證碼登入。");
             submit(setting, code.trimmed());
         });
}
void OaClient::submit(QJsonObject setting, QString code) {
    bool rsa = yes(setting.value("openRSA"));
    auto perform = [this, setting, code, rsa](QJsonValue info) {
        auto pub = info.toObject();
        QString loginId = rsa ? Security::encrypt(account, pub) : account;
        QString password = rsa ? Security::encrypt(secret, pub) : secret;
        json("/api/hrm/login/checkLogin",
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
              {"isRememberPassword", "true"}},
             false, [this](QJsonValue v) {
                 if (!yes(v.toObject().value("loginstatus")))
                     throw QString("登入未通過，請檢查帳密、驗證碼或是否需要額外驗證。");
                 authPhase = false;
                 signedIn = true;
                 if (logged) {
                     bool saved =
                         remember ? Security::save(origin, account, secret) : Security::forget(origin, account);
                     running = false;
                     auto cb = std::exchange(logged, {});
                     cb({});
                     if (!saved && message)
                         message("登入成功，但未能更新 Windows 認證管理員，請檢查本機設定。");
                 } else
                     lookup();
             });
    };
    if (rsa)
        json("/rsa/weaver.rsa.GetRsaInfo", {{"ts", QString::number(QDateTime::currentMSecsSinceEpoch())}}, true,
             perform);
    else
        perform({});
}
void OaClient::fetch(QString input, Result cb) {
    if (running || !signedIn) {
        cb({}, {}, "請先登入 OA。");
        return;
    }
    query = normalizeId(input);
    if (query.isEmpty()) {
        cb({}, {}, "請輸入單號。");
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
    json("/api/workflow/monitor/getSessionkey",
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
                 throw QString("無法取得查詢識別碼，請確認流程監控權限。");
             json("/api/ec/dev/table/datas",
                  {{"dataKey", key}, {"current", "1"}, {"sortParams", "[]"}, {"sessionkey", key}}, false,
                  [this](QJsonValue rows) { load(lookupId(rows, query)); });
         });
}
void OaClient::load(QString id) {
    json("/api/workflow/reqform/loadForm", {{"requestid", id}, {"ismonitor", "1"}}, false,
         [this, id](QJsonValue v) {
             auto obj = v.toObject();
             if (!obj.contains("maindata") && !obj.value("data").toObject().contains("maindata"))
                 throw QString("沒有表單主資料，請確認權限、流程 ID 或站台版本。");
             running = false;
             auto cb = std::exchange(result, {});
             cb(obj, id, {});
         });
}
