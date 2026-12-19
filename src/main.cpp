#include "dialogs.h"
#include "window.h"
static void seed(const Fields &fields, QString path) {
    Store db(fields);
    QStringList companies{"澄川機電", "霽光精密", "南嶼自動化", "松原電機", "澄川機電", "藍杉工業",
                          "華庭智造", "海岑動力", "上禾電氣",   "霽光精密", "沐辰科技", "南嶼自動化",
                          "嶺東裝備", "景旭電子", "華庭智造",   "山河電控"};
    QStringList elec{"林予安", "周恆", "陳嘉禾"}, mech{"江沐青", "許之遠", "沈樂"};
    for (int i = 0; i < companies.size(); ++i) {
        Record r;
        auto when = QDateTime::currentDateTime().addDays(-i / 2);
        when.setTime(QTime(15 - (i % 2) * 5, 26 - i));
        r.id = "MG-" + when.toString("yyyyMMdd") + "-" + QString::number(17 - i).rightJustified(3, '0');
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
        r.demand = {{"客户", r.customer},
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
        db.save(path, r, WriteMode::New, "範例小組");
    }
}
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    bool demo = app.arguments().contains("--demo");
    QCoreApplication::setOrganizationName("AIOA");
    QCoreApplication::setApplicationName(demo ? "ReviewDemo" : "Review");
    theme(app);
    Fields fields;
    if (!fields.load(app.applicationDirPath() + "/config/fields.json")) {
        Dialogs::info(nullptr, "啟動失敗", "找不到有效的 config/fields.json，請完整解壓縮應用程式資料夾。");
        return 2;
    }
    QTemporaryDir temp;
    QString local = demo ? temp.path()
                         : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/library";
    if (local.isEmpty() || !QDir().mkpath(local)) {
        Dialogs::info(nullptr, "啟動失敗", "無法建立本機工作區。");
        return 3;
    }
    if (demo) {
        try {
            seed(fields, local);
        } catch (const QString &e) {
            Dialogs::info(nullptr, "範例初始化失敗", e);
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
