#include "oa.h"
#include "security.h"
#include "store.h"
#include <QGuiApplication>
#include <functional>
#include <iostream>

namespace {
int passed = 0;
void check(bool ok, const char *name) {
    if (!ok)
        throw QString::fromUtf8(name);
    std::cout << "PASS  " << name << std::endl;
    ++passed;
}
void rejects(std::function<void()> task, const char *s) {
    bool threw = false;
    try {
        task();
    } catch (const QString &) {
        threw = true;
    }
    check(threw, s);
}
QByteArray bytes(QString fn) {
    QFile f(fn);
    if (!f.open(QIODevice::ReadOnly))
        throw "Cannot open " + fn;
    return f.readAll();
}
const QString mark = "MG-20260102-018";
void records(const Fields &fields, QJsonObject raw) {
    auto r = fields.parse(raw);
    check(r.id == mark && r.customer == "範例科技" && r.requestId == "812345",
          "loadForm id and customer from browser control");
    check(r.demand.value("主机形式") == "M4单主机" &&
              r.demand.value("测试功能") == "绝缘、匝间、未映射编码：99",
          "selection codes and unknown values");
    check(r.opinions.size() == 5 && r.opinions.value("电气负责人意见") == "检查工装\n确认 5 < 10",
          "five roles and HTML conversion");
    check(!r.demand.contains("申请人") && !r.demand.contains("电气负责人意见") &&
              r.demand.value("技术附件").toArray().at(0) == "圖紙_A.pdf",
          "exclusions and attachment filename");
    check(fields.training(r)["target"].toObject().size() == 2, "AI export excludes placeholder targets");
    auto list = raw["tableInfo"].toObject()["main"].toObject();
    raw["tableInfo"] = QJsonArray{list};
    check(fields.parse(raw).demand == r.demand, "list-shaped tableInfo");
    rejects([&] { fields.parse(raw, "1", "MG-MISMATCH"); }, "mismatched form id rejected");
    QJsonArray response{QJsonObject{{"requestmark", "MG-X"}, {"requestid", 21}},
                        QJsonObject{{"requestMark", mark}, {"requestId", 23}}};
    check(lookupId(QJsonObject{{"data", QJsonObject{{"rows", response}}}}, mark) == "23",
          "exact lookup across nested rows");
    rejects([&] { lookupId(response, "MG-Y"); }, "no fuzzy record selection");
    response.append(QJsonObject{{"mark", mark}, {"requestid", 22}});
    rejects([&] { lookupId(response, mark); }, "ambiguous id rejected");
    check(lookupId(QJsonArray{QJsonObject{{"requestidspan", "<span>812345</span>"}}}, mark) == "812345",
          "single row without mark");
    auto vacant = r;
    vacant.electric = "Alex";
    vacant.eDone = true;
    check(vacant.fillVacancies("Another", "Kai") && vacant.electric == "Alex" && vacant.eDone &&
              vacant.mechanical == "Kai",
          "batch fills vacancies only");
    check(!vacant.fillVacancies("Another", "Other"), "batch leaves occupied roles unchanged");
    QTemporaryDir dir;
    check(dir.isValid(), "temporary workspace");
    Store a(fields), b(fields);
    auto p = dir.path();
    const auto added = a.save(p, r, WriteMode::New, "Charlie");
    auto other = b.scan(p).items.first();
    check(!added.imported.isEmpty() && other.revision == added.revision,
          "independent clients see one imported record");
    rejects([&] { a.save(p, r, WriteMode::New, "D"); }, "duplicates preserved");
    auto draft = added;
    draft.electric = "Alex";
    draft.mechanical = "Kai";
    draft.eDone = true;
    draft.note = "waiting";
    draft.due = "2025-02-02";
    auto next = a.save(p, draft, WriteMode::EditGuide, "Charlie");
    other.mechanical = "Hana";
    rejects([&] { b.save(p, other, WriteMode::EditGuide, "Dana"); }, "stale concurrent writer blocked");
    r.demand.insert("new", "updated");
    auto fresh = b.save(p, r, WriteMode::RefreshOA, "Dana");
    check(fresh.imported == added.imported && fresh.electric == "Alex" && fresh.mechanical == "Kai" &&
              fresh.eDone && fresh.note == "waiting" && fresh.history.size() == 3 &&
              fresh.demand.contains("new"),
          "OA refresh preserves initial import and assignments");
    check(fresh.mine("Kai") && !fresh.mine("Alex") && fresh.overdue() && fresh.state() == "編寫中",
          "personal tasks, role completion and overdue flag");
    fresh.mechanical = "Kai,Lee";
    rejects([&] { b.save(p, fresh, WriteMode::EditGuide, "Dana"); }, "one person per role");
    fresh.mechanical = "Kai";
    fresh.requestId = "77";
    rejects([&] { b.save(p, fresh, WriteMode::RefreshOA, "Dana"); }, "request id collision blocked");
    fresh.requestId = "812345";
    fresh.mDone = true;
    auto done = a.save(p, fresh, WriteMode::EditGuide, "Charlie");
    check(done.state() == "已完成" && !done.overdue(), "both roles complete");
    auto name = p + "/out.json";
    a.exportFile(name, {done}, false);
    check(QJsonDocument::fromJson(bytes(name)).array().size() == 1 && !bytes(name).contains("sessionkey"),
          "only selected records exported");
    QTemporaryDir clone;
    auto copy = b.importFile(name, clone.path(), "Admin");
    check(copy.saved == 1 && b.scan(clone.path()).items.first().mechanical == "Kai",
          "round trip backup with assignments");
    check(a.exportFile(p + "/ai.jsonl", {done, Record{}}, true) == 1 && !bytes(p + "/ai.jsonl").contains("Kai"),
          "training JSONL omits assignees and empty rows");
    auto file = p + "/" + Store::filename(mark);
    QFile bad(file);
    if (bad.open(QIODevice::WriteOnly)) {
        bad.write("bad");
        bad.close();
    }
    check(!a.scan(p, true).warnings.isEmpty(), "damaged record reported");
    rejects([&] { a.save(p, r, WriteMode::RefreshOA, "Admin"); }, "corrupt data never overwritten");
}
void probe(const Fields &fields, QJsonObject form, QString key) {
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0))
        throw QString("loopback unavailable");
    int loginCount = 0, keyCount = 0, listCount = 0, forms = 0, captchaCount = 0;
    bool validCookies = true, validForms = true, validLogin = true;
    QString address = "http://127.0.0.1:" + QString::number(server.serverPort());
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            QByteArray packet = socket->property("p").toByteArray() + socket->readAll();
            socket->setProperty("p", packet);
            auto pivot = packet.indexOf("\r\n\r\n");
            if (pivot < 0)
                return;
            auto head = packet.left(pivot), body = packet.mid(pivot + 4);
            auto n = QRegularExpression("content-length: (\\d+)")
                         .match(QString::fromLatin1(head.toLower()))
                         .captured(1)
                         .toInt();
            if (body.size() < n)
                return;
            auto path = head.split(' ').at(1).split('?').first();
            QByteArray response = "{}", cookie;
            int http = 200;
            if (path.endsWith("getLoginForm")) {
                ++loginCount;
                response = R"({"loginSetting":{"openRSA":1,"hasValidateCode":"1","validateCodeKey":"K"}})";
                cookie = "Set-Cookie: PRE=ready; Path=/\r\n";
            } else if (path.endsWith("MakeValidateCode")) {
                validCookies &= head.contains("PRE=ready");
                response = "test-picture";
            } else if (path.endsWith("GetRsaInfo")) {
                response =
                    QJsonDocument(QJsonObject{{"rsa_pub", key}, {"rsa_code", "test"}, {"rsa_flag", "FLAG"}})
                        .toJson();
            } else if (path.endsWith("checkLogin")) {
                validLogin &= body.contains("validatecode=79") && body.count("FLAG") == 2 &&
                              !body.contains("dummy-pass") && head.contains("PRE=ready");
                response = R"({"loginstatus":"true"})";
                cookie = "Set-Cookie: OA=verified; Path=/; HttpOnly\r\n";
            } else {
                validCookies &= head.contains("OA=verified");
                if (path.endsWith("getSessionkey")) {
                    ++keyCount;
                    validForms &= body.contains("workcode=MG-20260102-018");
                    response = R"({"data":{"sessionkey":"ref"}})";
                } else if (path.endsWith("datas")) {
                    validForms &= body.contains("dataKey=ref") && body.contains("sessionkey=ref");
                    ++listCount;
                    if (listCount == 1)
                        response = QString("{\"msg\":\"查询超时\"}").toUtf8();
                    else
                        response = R"({"datas":[{"requestid":"812345","requestmark":"MG-20260102-018"}]})";
                } else if (path.endsWith("loadForm")) {
                    validForms &= body.contains("ismonitor=1") && body.contains("requestid=812345");
                    ++forms;
                    if (forms == 1 || forms > 3)
                        http = 401;
                    else
                        response = QJsonDocument(form).toJson();
                } else
                    http = 404;
            }
            socket->write("HTTP/1.1 " + QByteArray::number(http) +
                          " Test\r\nContent-Type: application/json\r\n" + cookie +
                          "Connection: close\r\nContent-Length: " + QByteArray::number(response.size()) +
                          "\r\n\r\n" + response);
            socket->disconnectFromHost();
        });
    });
    OaClient client;
    client.captcha = [&](QByteArray data) {
        ++captchaCount;
        return data == "test-picture" ? QString("79") : QString();
    };
    QEventLoop loop;
    QTimer guard;
    guard.setSingleShot(true);
    guard.setInterval(12500);
    QObject::connect(&guard, &QTimer::timeout, &loop, &QEventLoop::quit);
    QString error, found;
    QJsonObject response;
    auto wait = [&] {
        guard.start();
        loop.exec();
        if (!guard.isActive())
            throw QString("mock OA timed out");
        guard.stop();
    };
    client.login(address, "demo-test", "dummy-pass", false, [&](QString e) {
        error = e;
        loop.quit();
    });
    wait();
    if (!error.isEmpty())
        throw error;
    check(client.online() && validLogin && captchaCount == 1, "mock OA interactive captcha and RSA login");
    auto result = [&](QJsonObject o, QString id, QString e) {
        response = o;
        found = id;
        error = e;
        loop.quit();
    };
    client.fetch(mark, result);
    wait();
    if (!error.isEmpty())
        throw error;
    check(fields.parse(response, found, mark).id == mark && validForms && found == "812345",
          "monitor to datas to loadForm with exact id");
    check(loginCount == 2 && keyCount == 3 && listCount == 3 && forms == 2 && validCookies && captchaCount == 2,
          "cookie continuity, query timeout retry, re-login and replay once");
    client.fetch("812345", result);
    wait();
    check(error.isEmpty() && forms == 3 && keyCount == 3, "direct numeric requestid");
    client.fetch("812345", result);
    wait();
    check(!error.isEmpty() && !client.online() && forms == 5 && loginCount == 3,
          "permanent 401 stops after one retry");
}
} // namespace
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    try {
        Fields fields;
        check(fields.load("config/fields.json") && fields.options.size() >= 117,
              "original OA option dictionaries");
        auto raw = QJsonDocument::fromJson(bytes("examples/loadForm.json")).object();
        records(fields, raw);
        auto key = QString::fromLatin1(bytes("tests/public.b64").trimmed());
        QJsonObject pub{{"rsa_pub", key}, {"rsa_code", "salt"}, {"rsa_flag", "END"}};
        auto token = Security::encrypt("demo", pub);
        check(token.endsWith("END") && QByteArray::fromBase64(token.chopped(3).toLatin1()).size() == 256 &&
                  token != Security::encrypt("demo", pub),
              "RSA randomized padding and suffix");
        rejects([&] { Security::encrypt(QString(512, 'a'), pub); }, "oversize credentials rejected");
        check(OaClient::originFor("https://example.test/") == "https://example.test" &&
                  OaClient::originFor("https://name:pass@example.test/x").isEmpty(),
              "validate origin");
        probe(fields, raw, key);
        std::cout << "ALL PASS: " << passed << std::endl;
        return 0;
    } catch (const QString &s) {
        std::cerr << "FAIL " << s.toStdString() << std::endl;
        return 1;
    }
}
