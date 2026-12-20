#include "sheetdownload.h"
#include <QHostAddress>
#include <QSslError>
#include <QSslSocket>
#include <QTimer>
#include <QUrlQuery>

namespace SheetDownload {
namespace {

QString exportPath(const QUrl &url) {
    const QUrlQuery query(url);
    if (query.queryItemValue("api") != "SYNO.Office.Export")
        return {};
    return query.queryItemValue("path", QUrl::FullyDecoded);
}

QString certificateProblem(const QList<QSslError> &errors) {
    for (const auto &error : errors) {
        switch (error.error()) {
        case QSslError::HostNameMismatch:
            return "证书与地址不匹配。请在接口维护中填写 IT 确认的证书域名，或用默认浏览器下载。";
        case QSslError::CertificateExpired:
        case QSslError::CertificateNotYetValid:
            return "证书不在有效期内，请核对电脑时间和服务器证书有效期。";
        default:
            break;
        }
    }
    return "无法验证服务器证书，请联系 IT 核对证书链和本机的受信任证书。";
}
} // namespace

QString fileName(Sheet source) {
    return source == Sheet::Orders ? "01新版电机系统订单明细表1219.xlsx" : "03电机产线生产问题跟踪2026.xlsx";
}

QString certificateDetails(const QSslCertificate &certificate) {
    if (certificate.isNull())
        return "未收到服务器证书，请在浏览器中查看证书详情或咨询 IT。";
    const auto names = certificate.subjectAlternativeNames();
    auto dns = names.values(QSsl::DnsEntry);
    auto ips = names.values(QSsl::IpAddressEntry);
    dns.removeDuplicates();
    ips.removeDuplicates();
    auto show = [](const QStringList &list) { return list.isEmpty() ? QString("未列出") : list.join("、"); };
    return QString("证书域名（SAN）  %1\nIP 地址（SAN）  %2\n通用名称（CN，仅供参考）  %3\n有效期至  %4")
        .arg(show(dns), show(ips), show(certificate.subjectInfo(QSslCertificate::CommonName)),
             certificate.expiryDate().toLocalTime().toString("yyyy-MM-dd"));
}

// Only inspect the TLS handshake. No HTTP request, export parameters, credentials or trust changes.
void inspectCertificate(QObject *parent, std::function<void(QString)> done) {
    auto socket = new QSslSocket(parent);
    socket->setPeerVerifyMode(QSslSocket::VerifyPeer);
    auto finish = [socket, parent, done = std::move(done)](QString status) {
        if (socket->property("reported").toBool())
            return;
        socket->setProperty("reported", true);
        const auto details = status + "\n\n" + certificateDetails(socket->peerCertificate());
        socket->deleteLater();
        QTimer::singleShot(0, parent, [done, details] { done(details); });
    };
    QObject::connect(socket, &QSslSocket::sslErrors, socket,
                     [finish](const QList<QSslError> &errors) { finish(certificateProblem(errors)); });
    QObject::connect(socket, &QSslSocket::encrypted, socket,
                     [finish] { finish("按 IP 地址验证通过，证书域名可留空。"); });
    QObject::connect(socket, &QSslSocket::errorOccurred, socket, [finish](QAbstractSocket::SocketError) {
        finish("连接或证书验证失败，请核对内网及文件服务器。");
    });
    QTimer::singleShot(8000, socket, [finish] { finish("读取证书超时，请检查公司内网。"); });
    socket->connectToHostEncrypted("192.168.2.36", 5001);
}

QString normalize(QString input) {
    return input.trimmed().replace("\\&", "&").replace("&amp;", "&");
}

QString addressProblem(Sheet source, const QString &input, const QString &other) {
    QUrl url(normalize(input), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty() ||
        url.hasFragment())
        return "请填写完整的 HTTPS 表格导出地址。";
    auto path = exportPath(url);
    if (path.isEmpty() && QUrlQuery(url).queryItemValue("api") == "SYNO.Office.Export")
        return "群晖导出链接缺少文件路径，请重新复制完整链接。";
    const QUrl second(normalize(other), QUrl::StrictMode);
    if (url == second || (!path.isEmpty() && path == exportPath(second) && url.host() == second.host()))
        return "两项链接指向同一份文件。请分别复制订单明细和生产问题的导出链接，修改文件名无法切换文件。";
    auto opposite = source == Sheet::Orders ? Sheet::Production : Sheet::Orders;
    if (url.fileName(QUrl::FullyDecoded) == fileName(opposite))
        return "链接指向了另一张表，请核对导出地址。";
    return {};
}

bool validCertificateName(QString name) {
    name = name.trimmed();
    if (name.isEmpty())
        return true;
    static const QRegularExpression dns(
        R"(\A[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?(?:\.[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?)*\z)");
    return name.size() <= 253 && dns.match(name).hasMatch() && QHostAddress(name).isNull();
}

QString certificateNameFor(const QString &address, QString name) {
    const QUrl u(normalize(address), QUrl::StrictMode);
    if (!u.isValid() || u.scheme() != "https" || u.host() != "192.168.2.36" || u.port() != 5001 ||
        !validCertificateName(name))
        return {};
    return name.trimmed().toLower();
}

QNetworkReply *get(QNetworkAccessManager &manager, const QString &address, const QString &certificateName) {
    QNetworkRequest request{QUrl(normalize(address), QUrl::StrictMode)};
    // A changed certificate name must not reuse an already authenticated connection.
    manager.clearConnectionCache();
    const auto peer = certificateNameFor(address, certificateName);
    if (!peer.isEmpty())
        request.setPeerVerifyName(peer);
    request.setTransferTimeout(45000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setRawHeader("Cache-Control", "no-cache");
    auto reply = manager.get(request);
    QObject::connect(reply, &QNetworkReply::sslErrors, reply, [reply](const QList<QSslError> &errors) {
        reply->setProperty("certificateProblem", certificateProblem(errors));
    });
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > Workbook::maxBytes) {
            reply->setProperty("large", true);
            reply->abort();
        }
    });
    return reply;
}

// Do not show the raw URL, network error text or server response. All can contain credentials.
QString responseProblem(int status, QNetworkReply::NetworkError error, const QByteArray &data,
                        const QString &tls) {
    if (!tls.isEmpty())
        return tls;
    if (error == QNetworkReply::SslHandshakeFailedError)
        return "HTTPS 握手失败，请检查服务器证书、系统时间及 TLS 支持。";
    if (error == QNetworkReply::OperationCanceledError || error == QNetworkReply::TimeoutError)
        return "下载超时，已连续 45 秒未收到数据。请检查内网或稍后重试。";
    if (error == QNetworkReply::HostNotFoundError || error == QNetworkReply::ConnectionRefusedError ||
        error == QNetworkReply::NetworkSessionFailedError)
        return QString("无法连接文件服务器（网络错误 %1），请检查公司内网、服务器地址及端口。").arg(int(error));
    if (status == 401 || status == 403)
        return QString("HTTP %1，服务器拒绝访问。请检查共享权限，重新获取有效的导出链接。").arg(status);
    if (status == 404)
        return "HTTP 404，找不到文件，请重新复制导出链接。";
    if ((status >= 300 && status < 400) || error == QNetworkReply::InsecureRedirectError ||
        error == QNetworkReply::TooManyRedirectsError)
        return "下载发生重定向，请提供可直接下载 XLSX 的同站 HTTPS 链接。";
    if (status && status != 200)
        return QString("文件服务器返回 HTTP %1，请检查导出服务或稍后重试。").arg(status);
    if (error != QNetworkReply::NoError || !status)
        return QString("网络传输失败（错误 %1），请检查内网和服务器连接。").arg(int(error));
    return Workbook::contentProblem(data);
}

QString finish(QNetworkReply *reply, QByteArray &data) {
    if (reply->property("userCancelled").toBool())
        return "已取消下载。";
    if (reply->property("large").toBool())
        return "表格超过 32 MB，已停止下载。";
    if (reply->isOpen())
        data = reply->readAll();
    return responseProblem(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), reply->error(),
                           data, reply->property("certificateProblem").toString());
}
} // namespace SheetDownload
