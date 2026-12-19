#pragma once
#include <QtNetwork>
#include <functional>

class OaClient final : public QObject {
  public:
    using Done = std::function<void(QString)>;
    using Result = std::function<void(QJsonObject, QString, QString)>;
    using Captcha = std::function<QString(QByteArray)>;
    Captcha captcha;
    std::function<void(QString)> message;
    explicit OaClient(QObject *parent = nullptr) : QObject(parent) {}
    bool online() const {
        return signedIn;
    }
    bool busy() const {
        return running;
    }
    static QString originFor(QString text);
    void login(QString origin, QString username, QString password, bool remember, Done finished);
    void logout();
    void cancel();
    void fetch(QString query, Result callback);

  private:
    using Response = std::function<void(QByteArray)>;
    using JsonCallback = std::function<void(QJsonValue)>;
    QNetworkAccessManager net;
    QPointer<QNetworkReply> active;
    QString origin, account, secret, query;
    Done logged;
    Result result;
    bool signedIn = false, running = false, remember = false, authPhase = false, retried = false,
         keyRetried = false;
    void send(QString path, QMap<QString, QString> params, bool get, Response handler);
    void json(QString path, QMap<QString, QString> params, bool get, JsonCallback handler);
    void authenticate();
    void challenge(QJsonObject setting);
    void submit(QJsonObject setting, QString code);
    void lookup();
    void load(QString id);
    void fail(QString error);
    void expired();
    void clearSession();
};
