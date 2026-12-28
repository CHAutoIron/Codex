#pragma once
#include "review.h"
#include <QtNetwork>
#include <functional>

struct ReviewPage {
    QUrl url;
    QList<QNetworkCookie> cookies;
    bool allows(const QUrl &target) const;
};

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
    QString site() const {
        return origin;
    }
    using People = QMap<QString, QString>;
    using PeopleResult = std::function<void(People, QString)>;
    using Download = std::function<void(QByteArray, QString)>;
    void profile(std::function<void(QString, QString, QString)> cb);
    void department(PeopleResult cb);
    void attachment(QString link, Download cb);
    ReviewPage reviewPage(QString requestId) const;
    void logout();
    void cancel();
    void shutdown();
    void fetch(QString query, Result callback);

  private:
    using Response = std::function<void(QByteArray)>;
    using JsonCallback = std::function<void(QJsonValue)>;
    QNetworkAccessManager net;
    QPointer<QNetworkReply> active;
    QString origin, account, secret, query;
    Done logged, failure;
    bool beginRead(Done onError);
    void readPage(QString key, int page, People people, PeopleResult cb);
    void endRead();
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
