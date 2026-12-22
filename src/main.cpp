#include "update.h"
#include "endpoints.h"
#include "dialogs.h"
#include "window.h"
#ifdef Q_OS_WIN
static bool startRelease(const QStringList &args) {
    const auto cache = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/releases";
    auto current = qApp->applicationVersion();
    if (args.contains("--fetch-release")) {
        auto dir = QSettings().value("path").toString();
        if (dir.isEmpty())
            dir = Endpoints::defaultWorkspace();
        Update::fetch(dir, cache, args.last());
        return true;
    }
    if (args.contains("--local-release"))
        return false;
    auto exe = Update::latest(cache, current, cache);
    if (!exe.isEmpty())
        current = QFileInfo(exe).dir().dirName().section('-', 1, 1).mid(1);
    QProgressDialog progress("正在检查共享目录中的新版 AIOA…", "跳过本次检查", 0, 0);
    progress.setWindowTitle("AIOA 自动升级");
    progress.setMinimumDuration(600);
    QProcess worker;
    QEventLoop loop;
    QObject::connect(&worker, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), &loop,
                     &QEventLoop::quit);
    QObject::connect(&worker, &QProcess::errorOccurred, &loop, &QEventLoop::quit);
    QObject::connect(&progress, &QProgressDialog::canceled, &loop, &QEventLoop::quit);
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    worker.start(qApp->applicationFilePath(), QStringList{"--fetch-release", current});
    progress.setValue(0);
    if (worker.state() != QProcess::NotRunning)
        loop.exec();
    if (worker.state() != QProcess::NotRunning)
        worker.kill();
    progress.reset();
    auto newer = Update::latest(cache, current, cache);
    if (!newer.isEmpty())
        exe = newer;
    return !exe.isEmpty() &&
           QProcess::startDetached(exe, QStringList{"--local-release"}, QFileInfo(exe).path());
}
#endif
static void seed(QString path) {
    QStringList companies{"澄川机电", "霁光精密", "南屿自动化", "松原电机", "澄川机电", "蓝杉工业",
                          "华庭智造", "海岑动力", "上禾电气",   "霁光精密", "沐辰科技", "南屿自动化",
                          "岭东装备", "景旭电子", "华庭智造",   "山河电控"};
    QStringList elec{"林予安", "周恒", "陈嘉禾"}, mech{"江沐青", "许之远", "沈乐"};
    QJsonObject team;
    for (const auto &name : elec + mech)
        team[QString::number(team.size() + 1)] =
            QJsonObject{{"name", name}, {"owner", name}, {"role", elec.contains(name) ? "电气" : "结构"}};
    QFile roster(QDir(path).filePath("engineers.json"));
    if (!roster.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
        roster.write(QJsonDocument(team).toJson()) < 0)
        throw QString("无法生成示例名单。");
    for (int i = 0; i < companies.size(); ++i) {
        Record r;
        auto when = QDateTime::currentDateTime().addDays(-i / 2);
        when.setTime(QTime(15 - (i % 2) * 5, 26 - i));
        const QString prefix = i % 2 ? "MGSJ-" : (i % 4 ? "8P-" : "8A-");
        r.id = prefix + when.toString("yyyyMMdd") + "-" + QString::number(17 - i).rightJustified(3, '0');
        r.customer = companies.at(i);
        r.imported = when.toUTC().toString(Qt::ISODateWithMs);
        r.fetched = r.imported;
        r.requestId = QString::number(2001518 - i);
        if (i % 4 != 1)
            r.electric = elec[i % 3];
        if (i % 5 != 2)
            r.mechanical = mech[(i / 2) % 3];
        r.mDone = !r.mechanical.isEmpty() && (i % 4 == 3 || i == 6 || i == 10);
        r.eDone = !r.electric.isEmpty() && (i % 4 == 3 || i == 2 || i == 10);
        r.due = when.date().addDays(5).toString(Qt::ISODate);
        r.order["业务经理"] = i % 3 ? "程悦" : "吴明远";
        r.demand = {{"客户", r.customer},
                    {"申请人", i % 2 ? "苏晓" : "罗青"},
                    {"测试功能", i % 2 ? "交耐、匝间、电阻" : "绝缘、电阻、电感、转向"},
                    {"系统形式", i % 2 ? "立式机柜" : "双工位测试系统"},
                    {"主机形式", "M4 搭系统"},
                    {"工位数目", i % 2 ? "单工位" : "并行双工位"},
                    {"数据上传", "工控机串口上传"},
                    {"设备要求", "更换工装后可调取对应的测试参数，保留最近一次测试结果。"}};
        r.opinions = {{"电气负责人意见", "确认电机接口和采样通道，预留两组端子。"},
                      {"结构负责人意见", "按样件复核夹具定位孔距，出图前确认外形尺寸。"},
                      {"软件负责人意见", "增加测试结果导出项。"},
                      {"产品负责人意见", "按确认的技术方案执行。"},
                      {"订单组长二次审核", "待样件到位后复核。"}};
        if (i == 2 || i == 7) {
            r.initialChanged = true;
            r.previousInitial = "按原接线图编写。";
            r.opinions["订单组长初审"] = "增加端子说明，按新版接线图编写。";
            r.note = "请核对接线图版本。";
        }
        r.revision = QUuid::createUuid().toString(QUuid::WithoutBraces);
        r.history.append(QJsonObject{{"at", r.imported}, {"by", "示例小组"}, {"action", "创建示例"}});
        QFile file(QDir(path).filePath(Store::filename(r.id)));
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
            file.write(QJsonDocument(r.json()).toJson()) < 0)
            throw QString("无法生成示例。");
    }
}
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    bool demo = app.arguments().contains("--demo");
    QCoreApplication::setOrganizationName("AIOA");
    QCoreApplication::setApplicationName(demo ? "ReviewDemo" : "Review");
    theme(app);
#ifdef Q_OS_WIN
    if (!demo && startRelease(app.arguments()))
        return 0;
#endif
    Fields fields;
    if (!fields.load(app.applicationDirPath() + "/config/fields.json")) {
        Dialogs::info(nullptr, "启动失败", "找不到有效的 config/fields.json，请完整解压缩应用程序文件夹。");
        return 2;
    }
    QTemporaryDir temp;
    QString local = demo ? temp.path()
                         : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/library";
    if (local.isEmpty() || !QDir().mkpath(local)) {
        Dialogs::info(nullptr, "启动失败", "无法创建本机工作区。");
        return 3;
    }
    if (demo) {
        try {
            seed(local);
        } catch (const QString &e) {
            Dialogs::info(nullptr, "示例初始化失败", e);
            return 4;
        }
    }
    Window w(fields, local, demo);
    w.show();
#ifdef AIOA_RENDER
    QTimer::singleShot(1000, &w, [&] {
        w.grab().save("preview.png");
        app.quit();
    });
#endif
    return app.exec();
}
