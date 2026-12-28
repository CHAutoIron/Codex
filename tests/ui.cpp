#include "mockoa.h"
#include "security.h"
#include "window.h"
#include "dialogs.h"
#include "endpoints.h"
#include <iostream>

namespace {
QPushButton *findButton(QWidget *parent, QString text) {
    for (auto b : parent->findChildren<QPushButton *>())
        if (b->text().startsWith(text))
            return b;
    return nullptr;
}
bool until(std::function<bool()> ready, int ms = 5000) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < ms) {
        QApplication::processEvents(QEventLoop::AllEvents, 15);
        QThread::msleep(5);
    }
    return ready();
}
void require(bool ok, const char *s) {
    if (!ok)
        throw QString::fromUtf8(s);
    std::cout << "PASS  " << s << std::endl;
}
void settings(Window &w, QString action, bool login = false) {
    bool prompted = false, complete = false, opened = false;
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, &w, [&] {
        auto modal = QApplication::activeModalWidget();
        if (!modal)
            return;
        if (auto input = qobject_cast<QInputDialog *>(modal)) {
            prompted = input->labelText() == "请输入管理员密码";
            input->setTextValue("1234");
            input->accept();
            return;
        }
        if (modal->windowTitle() != "管理员设置") {
            modal->close();
            return;
        }
        bool version = false;
        for (auto label : modal->findChildren<QLabel *>())
            version |= label->text().contains("V1.0.1.0") && label->text().contains("wzl");
        complete = version && findButton(modal, "手动添加成员") && findButton(modal, "自动升级设置") &&
                   findButton(modal, "打开工作目录") && findButton(modal, "接口维护") &&
                   findButton(modal, "导入产品部人员") && findButton(modal, "导出完整") &&
                   findButton(modal, "导出训练") && findButton(modal, "退出管理") &&
                   findButton(modal, "修改密码") && findButton(modal, "加载生产问题") &&
                   findButton(modal, "加载建单明细") && findButton(modal, "负责人工作分析") &&
                   findButton(modal, "更新评审") && findButton(modal, "导入评审");
        auto b = findButton(modal, action);
        if (b && b->isEnabled()) {
            opened = true;
            b->click();
        } else
            modal->close();
        driver.stop();
    });
    driver.start(25);
    if (login) {
        auto b = findButton(&w, "管理员登录");
        require(b && !findButton(&w, "管理员设置"), "login is the only administrator entry");
        b->click();
        require(prompted && !opened && findButton(&w, "管理员设置"),
                "login changes button without opening settings");
    }
    findButton(&w, "管理员设置")->click();
    require(opened && complete && prompted == login, "single admin entry with tools, version and author");
}
void testClosing(const Fields &fields) {
    QTemporaryDir workspace;
    QSettings().setValue("path", workspace.filePath("missing"));
    {
        Window opening(fields, workspace.path(), false);
        opening.show();
        require(opening.close() && !opening.isVisible(), "closing during startup accepts the first click");
    }
    {
        Window offline(fields, workspace.path(), false);
        offline.show();
        bool alerted = false;
        QTimer watcher;
        QObject::connect(&watcher, &QTimer::timeout, &offline, [&] {
            if (auto modal = QApplication::activeModalWidget()) {
                alerted = true;
                modal->close();
            }
        });
        watcher.start(20);
        const bool unavailable = until([&] {
            for (auto item : offline.findChildren<QLabel *>())
                if (item->text().contains("将自动重试"))
                    return true;
            return false;
        });
        watcher.stop();
        require(unavailable && !alerted && !QApplication::activeModalWidget(),
                "missing workspace does not trap user behind a modal");
        require(offline.close() && !offline.isVisible(), "offline workspace closes immediately");
    }
    QSettings().remove("path");
    // Hold an I/O operation across cancellation just as a blocked filesystem call would be held.
    auto started = std::make_shared<QSemaphore>();
    auto release = std::make_shared<QSemaphore>();
    auto finished = std::make_shared<QSemaphore>();
    bool stale = false, fresh = false;
    BackgroundRead reader;
    reader.start(
        [=] {
            started->release();
            release->tryAcquire(1, 5000);
            finished->release();
        },
        [&](QString) { stale = true; });
    require(started->tryAcquire(1, 2000), "isolated workspace read started");
    QElapsedTimer elapsed;
    elapsed.start();
    reader.cancel();
    require(!reader.busy() && elapsed.elapsed() < 500 && !finished->available(),
            "cancel never waits for an unresponsive file server");
    reader.start([] {}, [&](QString) { fresh = true; });
    release->release();
    require(until([&] { return fresh && finished->available(); }) && !stale,
            "late read cannot replace the new workspace");
}

void testGuideTools(const Fields &fields) {
    QTemporaryDir tmp;
    QSettings().setValue("path", tmp.path());
    Store data(fields);
    data.unlock(tmp.path(), "1234");
    Record r;
    r.id = "8A-099";
    r.commentChanged = true;
    r.previousComment = "旧";
    r.opinions["二次修改注释"] = "新";
    data.save(tmp.path(), r, WriteMode::New, "测试");
    Window w(fields, tmp.path(), false);
    w.show();
    auto all = findButton(&w, "所有指南");
    require(until([&] { return all->text().endsWith("0"); }), "new tools workspace started");
    settings(w, "返回工作台", true);
    QTimer driver;
    bool checked = false;
    QObject::connect(&driver, &QTimer::timeout, &w, [&] {
        auto panel = QApplication::activeModalWidget();
        if (!panel || panel->windowTitle() == "管理员设置")
            return;
        if (auto path = panel->findChild<QLineEdit *>("releaseFolder")) {
            path->setText(R"(\\192.168.2.36\测试\发布)");
            findButton(panel, "保存设置")->click();
        } else if (auto name = panel->findChild<QLineEdit *>("memberName")) {
            name->setText("测试成员");
            panel->findChild<QComboBox *>("memberRole")->setCurrentIndex(1);
            findButton(panel, "添加成员")->click();
        } else if (auto hours = panel->findChild<QDoubleSpinBox *>("指南预计用时")) {
            hours->setValue(4.5);
            for (auto c : panel->findChildren<QCheckBox *>())
                if (c->text() == "开始时间")
                    c->setChecked(true);
            panel->findChild<QDateTimeEdit *>("planStart")
                ->setDateTime(QDateTime::currentDateTime().addDays(-1));
            auto m = panel->findChild<QCheckBox *>("结构完成");
            auto e = panel->findChild<QCheckBox *>("电气完成");
            m->click();
            auto stamp = m->property("finishedAt").toString();
            findButton(panel, "完成整份指南")->click();
            checked = m->isChecked() && e->isChecked() && !stamp.isEmpty() &&
                      stamp == m->property("finishedAt").toString();
            findButton(panel, "保存")->click();
        } else
            panel->close();
    });
    driver.start(35);
    settings(w, "自动升级设置");
    require(until([&] {
                bool saved = false;
                for (auto item : w.findChildren<QLabel *>())
                    saved |= item->text().contains("已保存自动升级目录");
                if (!saved)
                    return false;
                QFile file(tmp.filePath("aioa-updates.txt"));
                return file.open(QIODevice::ReadOnly) &&
                       QString::fromUtf8(file.readAll()) == "//192.168.2.36/测试/发布";
            }),
            "shared release folder saved as UNC");
    settings(w, "手动添加成员");
    require(until([&] { return w.findChild<QComboBox *>("personFilter")->findText("测试成员") >= 0; }) &&
                data.scan(tmp.path(), true).engineers.names("电气") == QStringList{"测试成员"},
            "manual member selectable without OA");
    auto changed = findButton(&w, "评审变更");
    changed->click();
    auto ignore = findButton(&w, "一键忽略");
    require(ignore && ignore->isVisible(), "ignore action for admin in changed reviews");
    ignore->click();
    require(until([&] { return changed->text().endsWith("0"); }) &&
                !data.scan(tmp.path(), true).items.first().hasChanges(),
            "single click clears changes");
    all->click();
    auto edit = findButton(&w, "编辑分工");
    require(edit && edit->isEnabled(), "unassigned review can be edited");
    edit->click();
    driver.stop();
    require(checked && until([&] {
                for (auto l : w.findChildren<QLabel *>())
                    if (l->text().contains("电气完成") && l->text().contains("结构完成") &&
                        l->text().contains("4.50 小时"))
                        return true;
                return false;
            }),
            "unassigned guide completion shows two timestamps and manual total");
    auto saved = data.scan(tmp.path(), true).items.first();
    require(saved.state() == "已完成" && !saved.plan.start.isEmpty() && saved.electric.isEmpty() &&
                saved.mechanical.isEmpty(),
            "guide saved without placeholder owners");
    w.close();
}

void testLocalSheets(const Fields &fields) {
    QTemporaryDir workspace;
    QSettings().setValue("path", workspace.path());
    Window w(fields, workspace.path(), false);
    w.show();
    auto all = findButton(&w, "所有指南");
    require(until([&] { return all->text().endsWith("0"); }), "empty local workspace ready");
    settings(w, "返回工作台", true);
    const auto sample = QFileInfo("tests/guides.xlsx").absoluteFilePath();
    require(QFileInfo::exists(sample), "local workbook fixture is present");
    auto choose = [&](QString action, QString tab, bool cancel) {
        QTimer drive;
        bool selected = false;
        QObject::connect(&drive, &QTimer::timeout, &w, [&] {
            auto modal = QApplication::activeModalWidget();
            if (!modal || modal->windowTitle() == "管理员设置")
                return;
            auto picker = qobject_cast<QFileDialog *>(modal);
            if (!picker || selected) {
                modal->close();
                return;
            }
            selected = picker->windowTitle().contains(tab) && picker->fileMode() == QFileDialog::ExistingFile &&
                       picker->selectedNameFilter() == "Excel 工作簿 (*.xlsx)";
            if (cancel || !selected) {
                picker->reject();
                return;
            }
            // Enter the full path in the focused Qt file selector, as a user would.
            auto name = picker->findChild<QLineEdit *>("fileNameEdit");
            if (name)
                name->setText(QDir::toNativeSeparators(sample));
            else
                picker->selectFile(sample);
            selected = picker->selectedFiles().size() == 1 &&
                       QFileInfo(picker->selectedFiles().first()) == QFileInfo(sample);
            if (selected)
                static_cast<QDialog *>(picker)->accept();
            else
                picker->reject();
        });
        drive.start(30);
        settings(w, action);
        drive.stop();
        return selected;
    };
    require(choose("加载生产问题", "需升级指南明细-工艺更新", true) && all->text().endsWith("0"),
            "cancel local selection without changes");
    require(choose("加载建单明细", "硬件", false) &&
                until([&] { return all->text().endsWith("1") && findButton(&w, "指南编写")->isChecked(); }),
            "local orders selected without OA login");
    require(choose("加载生产问题", "需升级指南明细-工艺更新", false) &&
                until([&] { return all->text().endsWith("3") && findButton(&w, "生产问题升级")->isChecked(); }),
            "local issues selected from the matching worksheet without OA login");
    bool metricCheck = false;
    QTimer inspect;
    QObject::connect(&inspect, &QTimer::timeout, &w, [&] {
        auto dlg = QApplication::activeModalWidget();
        if (!dlg || dlg->windowTitle() == "管理员设置")
            return;
        auto person = dlg->findChild<QComboBox *>("analysisOwner");
        auto type = dlg->findChild<QComboBox *>("analysisKind");
        auto table = dlg->findChild<QTableWidget *>("analysisTable");
        auto amount = dlg->findChild<QLabel *>("orderAmount");
        if (person && type && table && amount) {
            metricCheck = amount->text().remove(',') == "761254.00" && table->rowCount() == 4;
            person->setCurrentText("B");
            metricCheck &= table->rowCount() == 1 && table->item(0, 2)->text() == "2" && amount->text() == "—";
            type->setCurrentText("性能");
            metricCheck &= table->item(0, 2)->text() == "0";
            type->setCurrentText("绕线");
            metricCheck &= table->item(0, 2)->text() == "2";
        }
        dlg->close();
    });
    inspect.start(30);
    settings(w, "负责人工作分析");
    inspect.stop();
    require(metricCheck, "admin statistics filter owner and type across all imported records");
    w.close();
}
void testDelivery(const Fields &fields) {
    QTemporaryDir workspace;
    Record record;
    record.id = "8A-100";
    record.requestId = "710";
    record.fetched = clockNow();
    record.demand["订单组长初审"] = "旧意见";
    record.attachments.append({"sample.jpg", "1K", "9", "field01"});
    record.electric = "王测试";
    record.mechanical = "乙";
    record.due = "2028-01-01";
    record.order = {{"订单金额", "8732156"}, {"订单数量", "123"}};
    Store initial(fields);
    initial.unlock(workspace.path(), "1234");
    initial.save(workspace.path(), record, WriteMode::New, "测试");
    auto upgrade = record;
    upgrade.id = "PD-102";
    upgrade.electric = "甲";
    upgrade.opinions["电气负责人意见"] = "电气评审";
    upgrade.demand["二次修改注释"] = "旧注释";
    upgrade.order["业务经理"] = "王测试";
    upgrade.requestId = "712";
    upgrade.eDone = upgrade.mDone = true;
    initial.save(workspace.path(), upgrade, WriteMode::New, "测试");
    Record production;
    production.id = "SCWT-103";
    production.demand = {{"评审信息", "示例型号：8A01-20260809-007"},
                         {"生产订单号", "PO100"},
                         {"序列号", "123"},
                         {"设计问题描述（汇总）", "示例描述"},
                         {"实际完成时间", "2026-05-06"}};
    initial.save(workspace.path(), production, WriteMode::New, "测试");
    Record skipped;
    skipped.id = "MGSJ-217";
    skipped.requestId = "717";
    initial.save(workspace.path(), skipped, WriteMode::New, "测试");
    Letter offline;
    offline.title = "离线通知";
    offline.body = "请核对昨日分工";
    offline.recipients = QStringList{"王测试"};
    initial.post(workspace.path(), offline, {}, "管理员");
    QTcpServer server;
    require(server.listen(QHostAddress::LocalHost, 0), "local notification server");
    const auto site = "http://127.0.0.1:" + QString::number(server.serverPort());
    qputenv("OA_BASE_URL", site.toUtf8());
    int forms = 0, upgradeForms = 0;
    bool pageOpened = false, cancelReminder = false, readOffline = false, unexpectedRequest = false;
    serveMock(server, [&](const QByteArray &path, const QByteArray &head, const QByteArray &body,
                          QByteArray &response, QByteArray &cookie, int &http) {
        if (path.endsWith("getLoginForm"))
            response = R"({"loginSetting":{"openRSA":false}})";
        else if (path.endsWith("checkLogin")) {
            response = R"({"loginstatus":true})";
            cookie = "Set-Cookie: OA=test; Path=/\r\n";
        } else if (path.endsWith("loadForm") && body.contains("requestid=717")) {
            ++forms;
            ++upgradeForms;
            response = upgradeForms == 1
                ? R"({"maindata":{"field10433":{"value":"MGSJ-217"},"field10800":{"value":"电气旧"},"field10801":{"value":"结构旧"}}})"
                : R"({"maindata":{"field10433":{"value":"MGSJ-217"},"field10800":{"value":"电气新"},"field10801":{"value":"结构新"}}})";
        } else if (path.endsWith("loadForm") && body.contains("requestid=710")) {
            ++forms;
            response =
                R"({"tableInfo":{"main":{"fieldinfomap":{"8752":{"fieldlabel":"单号"},"999":{"fieldlabel":"订单组长初审"}}}},"maindata":{"field999":{"value":"新意见"},"field8752":{"value":"8A-100"},"field01":{"specialobj":{"filedatas":[{"filename":"sample.jpg","imagefileid":9,"loadlink":"/weaver/weaver.file.FileDownload?fileid=fresh"}]}}}})";
        } else if (path.endsWith("loadForm") && body.contains("requestid=712")) {
            ++forms;
            response = R"({"tableInfo":{"main":{"fieldinfomap":{
             "998":{"fieldlabel":"二次修改注释"},"999":{"fieldlabel":"订单组长初审"},
             "995":{"fieldlabel":"行业特殊需求"},"996":{"fieldlabel":"已与研发确认信息内容"}}}},
             "maindata":{"field8752":{"value":"PD-102"},"field999":{"value":"旧意见"},
             "field998":{"value":"新增注释"},"field995":{"value":"防尘"},"field996":{"value":"已确认"},"field8772":{"value":"电气评审"}}})";
        } else if (path.endsWith("FileDownload") && head.contains("fileid=fresh") && head.contains("OA=test")) {
            QImage image(30, 20, QImage::Format_RGB32);
            image.fill(Qt::blue);
            QBuffer buf(&response);
            buf.open(QIODevice::WriteOnly);
            image.save(&buf, "JPEG");
        } else if (path.endsWith("getUserInfo") && head.startsWith("GET ")) {
            response = R"({"status":true,"userid":99,"loginid":"王测试"})";
        } else if (path.endsWith("getHrmSearchResult") && body.contains("departmentid=560") &&
                   body.contains("tabkey=default_3") && body.contains("showAllLevel=1")) {
            response = R"({"sessionkey":"sample"})";
        } else if (path.endsWith("datas") && body.contains("dataKey=sample") &&
                   body.contains("sortParams=%5B%5D")) {
            response = body.contains("current=1")
                           ? R"({"datas":[{"id":28,"lastname":"甲"},{"id":"31","lastname":"乙"}],"pageSize":2})"
                           : R"({"datas":[{"id":32,"lastname":"丙"}],"pageSize":2})";
        } else {
            unexpectedRequest = true;
            http = 404;
        }
    });
    QSettings().setValue("path", workspace.path());
    Window w(fields, workspace.path(), false);
    w.show();
    auto notify = findButton(&w, "通知");
    require(notify && until([&] { return findButton(&w, "所有指南")->text().endsWith("0"); }) &&
                !notify->isEnabled(),
            "signed out user sees no reviews");
    const auto emptyPage = w.findChild<QWidget *>("emptyPage");
    bool showsMemberHint = false;
    for (auto item : w.findChildren<QLabel *>())
        showsMemberHint |= item->isVisible() &&
                           (item->text().contains("成员模式") || item->text().contains("可筛选和编辑备注"));
    require(emptyPage->isVisible() && !showsMemberHint && !findButton(&w, "打开示例工作区"),
            "startup empty page has no member notice or demo button");
    findButton(&w, "指南编写")->click();
    QString result;
    int loginDialogs = 0;
    bool presetWorks = false, oaRoutes = false, resetRoutes = false;
    bool previewed = false, readOnly = false, httpWarning = false, automaticAvailable = false;
    const auto chosenDate = QDate::currentDate().addDays(12);
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, &w, [&] {
        auto dialog = QApplication::activeModalWidget();
        if (!dialog)
            return;
        if (dialog->objectName() == "reviewBrowser") {
            pageOpened = dialog->windowTitle().contains(record.id);
            dialog->close();
            return;
        }
        auto inputs = dialog->findChildren<QLineEdit *>();
        if (auto input = qobject_cast<QInputDialog *>(dialog)) {
            input->setTextValue("1234");
            input->accept();
        } else if (dialog->windowTitle() == "登录泛微 OA" && inputs.size() == 3 &&
                   inputs.first()->text() == site) {
            ++loginDialogs;
            auto checks = dialog->findChildren<QCheckBox *>();
            if (checks.size() == 2) {
                checks.first()->setChecked(true);
                automaticAvailable = checks.last()->isEnabled();
                checks.first()->setChecked(false);
            }
            inputs[1]->setText("test");
            inputs[2]->setText("mock-only");
            QTimer::singleShot(0, findButton(dialog, "继续登录"), &QPushButton::click);
        } else if (dialog->windowTitle() == "HTTP 连接提示") {
            httpWarning = true;
            dialog->close();
        } else if (dialog->windowTitle() == "接口维护") {
            auto root = dialog->findChild<QLineEdit *>("oaSite");
            auto form = dialog->findChild<QLineEdit *>("route_form");
            auto reset = findButton(dialog, "恢复默认路径");
            oaRoutes = root && root->text() == site && inputs.size() == Endpoints::routes().size() + 1 &&
                       !dialog->findChild<QTabWidget *>() && !findButton(dialog, "测试直连") &&
                       !findButton(dialog, "浏览器下载") && !findButton(dialog, "查看证书");
            if (form && reset) {
                form->setText("/test");
                reset->click();
                resetRoutes = form->text() == "/api/workflow/reqform/loadForm";
            }
            dialog->close();
        } else if (dialog->windowTitle() == "产品部工程师分类") {
            auto roster = dialog->findChild<QTableWidget *>();
            for (int i = 0; i < roster->rowCount(); ++i)
                qobject_cast<QComboBox *>(roster->cellWidget(i, 2))->setCurrentIndex(i % 2 + 1);
            findButton(dialog, "保存分类")->click();
        } else if (dialog->windowTitle() == "重新指定截止日期") {
            dialog->findChild<QDateEdit *>()->setDate(chosenDate);
            findButton(dialog, "转入指南编写")->click();
        } else if (dialog->windowTitle() == "发送站内通知") {
            if (cancelReminder) {
                dialog->close();
                return;
            }
            dialog->findChild<QPlainTextEdit *>("noticeText")->setPlainText("请今天核对参数");
            findButton(dialog, "确认发送")->click();
        } else if (dialog->windowTitle() == "站内消息") {
            readOffline = dialog->findChild<QPlainTextEdit *>("messageContents")
                              ->toPlainText()
                              .contains("请核对昨日分工");
            findButton(dialog, "标为已读")->click();
        } else {
            if (dialog->windowTitle() == "查看附件") {
                for (auto l : dialog->findChildren<QLabel *>())
                    previewed |= !l->pixmap(Qt::ReturnByValue).isNull();
            }
            if (auto preset = findButton(dialog, "默认共享目录")) {
                preset->click();
                for (auto input : inputs)
                    presetWorks |= QDir::fromNativeSeparators(input->text()) == Endpoints::defaultWorkspace();
            }
            for (auto input : inputs)
                readOnly |= input->text() == "王测试" && input->isReadOnly();
            if (auto box = qobject_cast<QMessageBox *>(dialog))
                result = box->text();
            dialog->close();
        }
    });
    auto table = w.findChild<QTableView *>();
    auto search = w.findChild<QLineEdit *>("guideSearch");
    driver.start(30);
    findButton(&w, "登录 OA")->click();
    require(until([&] { return table->model()->rowCount() == 1; }) &&
                findButton(&w, "所有指南")->text().endsWith("1") &&
                table->model()->index(0, 0).data() == record.id,
            "OA identity limits records and counts to own responsibilities");
    auto mail = w.findChild<QPushButton *>("inboxButton");
    require(mail && until([&] { return mail->text().endsWith("1"); }),
            "offline notification appears after login");
    mail->click();
    require(readOffline && until([&] { return mail->text() == "消息"; }),
            "member reads and acknowledges notification");
    auto link = w.findChild<QLabel *>("reviewLink");
    auto refresh = w.findChild<QPushButton *>("refreshReview");
    require(link && link->text().contains("href=") && refresh && !refresh->isVisible(),
            "members see an OA hyperlink without update permission");
    auto before = initial.scan(workspace.path(), true).items;
    link->linkActivated("review");
    require(until([&] { return pageOpened; }) && loginDialogs == 1 && forms == 1,
            "member opens review with existing OA session without a new login");
    auto after = initial.scan(workspace.path(), true).items;
    require(before.size() == after.size() && std::equal(before.cbegin(), before.cend(), after.cbegin(),
                [](const Record &x, const Record &y) { return x.revision == y.revision; }),
            "viewing a review does not update the workspace");
    driver.stop();
    auto business = w.findChild<QLineEdit *>("businessSearch");
    business->setText("王测试");
    require(table->model()->rowCount() == 0, "business matches never extend member visibility");
    business->clear();
    search->setText("8732156");
    require(until([&] { return table->model()->rowCount() == 0; }), "amount excluded from member search");
    search->clear();
    require(until([&] { return table->model()->rowCount() == 1; }), "restore selection after search");
    auto edit = findButton(&w, "编辑分工");
    require(edit && !edit->isEnabled() && !findButton(&w, "更新评审") && !findButton(&w, "加载建单明细") &&
                !findButton(&w, "加载生产问题") && !findButton(&w, "导入评审") &&
                findButton(&w, "管理员登录") && !findButton(&w, "导入产品部人员") &&
                !findButton(&w, "接口维护") && !findButton(&w, "打开工作目录") && !findButton(&w, "导出"),
            "member has no active edit controls or extra admin entries");
    edit->click();
    require(!QApplication::activeModalWidget(), "member edit click is silent");
    auto tabs = w.findChild<QTabWidget *>();
    require(tabs && tabs->tabText(4) == "备注内容", "notes after history");
    tabs->setCurrentIndex(4);
    QTimer::singleShot(50, &w, [&] {
        auto dialog = QApplication::activeModalWidget();
        if (!dialog)
            return;
        if (auto text = dialog->findChild<QPlainTextEdit *>()) {
            text->setPlainText("member note");
            findButton(dialog, "保存备注")->click();
        } else
            dialog->close();
    });
    findButton(&w, "编辑备注")->click();
    require(
        until([&] { return w.findChild<QPlainTextEdit *>("noteContents")->toPlainText() == "member note"; }),
        "member saves shared notes without admin challenge");
    tabs->setCurrentIndex(0);
    settings(w, "返回工作台", true);
    findButton(&w, "生产问题升级")->click();
    require(table->model()->rowCount() == 1 &&
                table->model()->index(0, 0).data().toString() == "8A01-20260809-007" &&
                table->model()->index(0, 3).data().toString() == "示例描述",
            "production table displays the parsed review and original description");
    bool shown = false, detailsOrdered = false;
    for (auto l : w.findChildren<QLabel *>())
        shown |= l->property("mark").toString() == "8A01-20260809-007";
    for (auto l : tabs->findChildren<QTextBrowser *>()) {
        auto text = l->toPlainText();
        qsizetype pos = 0;
        bool ordered = true;
        for (const auto &title : Record::productionFields()) {
            auto at = text.indexOf(title, pos);
            if (at < 0) {
                ordered = false;
                break;
            }
            pos = at + title.size();
        }
        detailsOrdered |= ordered && text.contains("示例型号：8A01-20260809-007") && text.contains("尚未填写");
    }
    require(shown && detailsOrdered, "details show the reference and keep source fields in worksheet order");
    findButton(&w, "指南编写")->click();
    for (int i = 0; i < table->model()->rowCount(); ++i)
        if (table->model()->index(i, 0).data().toString() == record.id)
            table->selectRow(i);
    driver.start(30);
    notify->click();
    require(until([&] { return mail->text().endsWith("1"); }),
            "online guide notification updates unread badge");
    Mailbox box;
    auto delivered = box.receive(workspace.path(), "31", "乙");
    require(delivered.size() == 1 && delivered.first().body == "请今天核对参数" && !unexpectedRequest,
            "edited notification delivered through shared files only");
    require(loginDialogs == 1 && !httpWarning && automaticAvailable,
            "HTTP login has no confirmation and allows automatic option with remembered credentials");
    auto details = tabs->widget(0)->findChild<QTextBrowser *>();
    if (!details)
        details = qobject_cast<QTextBrowser *>(tabs->widget(0));
    require(details && details->toPlainText().contains("8732156"), "admin sees protected order data");
    bool avatar = false;
    for (auto item : w.findChildren<QLabel *>())
        avatar |= item->text() == "测试";
    bool profile = false;
    for (auto item : w.findChildren<QLabel *>())
        profile |= item->text() == "王测试";
    require(avatar && !profile, "only the avatar appears in the header");
    driver.stop();
    QTimer::singleShot(80, &w, [&] { driver.start(30); });
    settings(w, "工作区设置");
    require(readOnly, "OA profile is read only in preferences");
    require(presetWorks, "restore full network workspace without applying");
    driver.stop();
    QTimer::singleShot(80, &w, [&] { driver.start(30); });
    settings(w, "接口维护");
    require(oaRoutes, "maintenance exposes only the OA site and API routes");
    require(resetRoutes, "restore default OA routes");
    auto open = findButton(&w, "查看附件");
    require(open && open->isEnabled(), "attachment available after reading stored record");
    open->click();
    require(until([&] { return previewed; }), "fresh attachment link and authenticated JPEG preview");
    driver.stop();
    settings(w, "导入产品部人员");
    driver.start(30);
    require(until([&] { return w.findChild<QComboBox *>("personFilter")->findText("丙") >= 0; }) &&
                initial.scan(workspace.path()).engineers.names("结构").size() == 2,
            "import department members from successive pages");
    auto changed = findButton(&w, "评审变更");
    search->setText("no-matching-record");
    require(until([&] { return table->model()->rowCount() == 0; }), "empty filtered table");
    forms = 0;
    driver.stop();
    settings(w, "更新评审");
    driver.start(30);
    require(until([&] { return changed->text().endsWith("2"); }, 10000) && forms == 3 && upgradeForms == 1 &&
                !unexpectedRequest, "refresh updates hidden 8A, PD and MGSJ, skips production");
    changed->click();
    require(search->text().isEmpty(), "change list opens across search filters");
    auto reopen = findButton(&w, "指南已下");
    auto remind = findButton(&w, "指南未下");
    require(table->model()->rowCount() == 2 && table->model()->index(0, 0).data(Qt::BackgroundRole).isValid() &&
                tabs->currentIndex() == 4 && reopen->isVisible() && remind->isVisible(),
            "changed review row, change filter and both actions in notes");
    table->selectRow(table->model()->index(0, 0).data().toString() == upgrade.id ? 0 : 1);
    auto compare = findButton(&w, "二次修改注释已变更");
    require(compare, "comment-only change highlighted");
    compare->click();
    auto comparison = qobject_cast<QTextBrowser *>(tabs->currentWidget());
    const auto text = comparison ? comparison->toPlainText() : QString();
    require(text.contains("旧注释") && text.contains("新增注释"),
            "visible before and after comment comparison");
    auto start = text.indexOf("已与研发确认信息内容");
    require(start >= 0 && text.indexOf("行业特殊需求") > start &&
                text.indexOf("二次修改注释", start) > text.indexOf("行业特殊需求") &&
                text.indexOf("电气负责人意见") > text.indexOf("二次修改注释", start),
            "opinion display order");
    tabs->setCurrentIndex(4);
    reopen->click();
    require(until([&] {
                return findButton(&w, "指南编写")->isChecked() &&
                       table->currentIndex().data().toString() == upgrade.id;
            }) &&
                changed->text().endsWith("1") && table->model()->rowCount() == 2 &&
                table->currentIndex().siblingAtColumn(5).data().toString() ==
                    chosenDate.toString(Qt::ISODate) &&
                !table->currentIndex().data(Qt::BackgroundRole).isValid(),
            "reopen moves upgrade to writing with selected deadline");
    changed->click();
    require(table->model()->rowCount() == 1 && remind->isVisible(), "remaining changed record selected");
    cancelReminder = true;
    remind->click();
    require(changed->text().endsWith("1") && box.receive(workspace.path(), "31", "乙").size() == 1,
            "cancelling a notice preserves the alert");
    cancelReminder = false;
    remind->click();
    require(until([&] { return changed->text().endsWith("0"); }) && !unexpectedRequest &&
                box.receive(workspace.path(), "31", "乙").size() == 2 && table->model()->rowCount() == 0,
            "persisting the reminder clears the highlight");
    findButton(&w, "指南编写")->click();
    for (int i = 0; i < table->model()->rowCount(); ++i)
        if (table->model()->index(i, 0).data().toString() == record.id)
            table->selectRow(i);
    findButton(&w, "指南升级")->click();
    require(table->model()->rowCount() == 1 && refresh->isVisible() && refresh->isEnabled(),
            "admin has a single-review refresh button for upgrades");
    refresh->click();
    require(until([&] { return changed->text().endsWith("1"); }) && forms == 4 && upgradeForms == 2 &&
                table->currentIndex().data() == skipped.id && tabs->currentIndex() == 4,
            "single upgrade refresh only fetches selected request and keeps selection");
    auto roleCompare = findButton(&w, "共 2 项变更");
    require(roleCompare && roleCompare->isVisible(), "two professional changes offer a comparison");
    roleCompare->click();
    auto diff = qobject_cast<QTextBrowser *>(tabs->currentWidget())->toPlainText();
    require(diff.contains("电气旧") && diff.contains("电气新") && diff.contains("结构旧") &&
                diff.contains("结构新"), "professional changes show before and after values");
    tabs->setCurrentIndex(4);
    findButton(&w, "一键忽略本次变更")->click();
    require(until([&] { return changed->text().endsWith("0"); }), "single professional change ignored");
    findButton(&w, "指南编写")->click();
    for (int i = 0; i < table->model()->rowCount(); ++i)
        if (table->model()->index(i, 0).data().toString() == record.id)
            table->selectRow(i);
    require(details->toPlainText().contains("8732156"), "protected fields loaded after change resolution");
    findButton(&w, "退出 OA")->click();
    require(!findButton(&w, "编辑分工")->isEnabled(), "logout exits admin mode");
    require(!details->toPlainText().contains("8732156") && findButton(&w, "管理员登录") &&
                table->model()->rowCount() == 0 && details->toPlainText().isEmpty(),
            "logout clears all reviews and details");
#ifdef Q_OS_WIN
    const auto account = QUuid::createUuid().toString(QUuid::WithoutBraces);
    require(Security::save(site, account, "mock-only"), "save isolated loopback test credential");
    auto cleanup = qScopeGuard([&] { Security::forget(site, account); });
    QSettings().setValue("oa/user", account);
    QSettings().setValue("oa/automatic", true);
    findButton(&w, "登录 OA")->click();
    require(until([&] { return table->model()->rowCount() == 1; }) && loginDialogs == 1 && !httpWarning &&
                findButton(&w, "退出 OA"),
            "HTTP automatic login from Windows credential manager");
    require(until([&] {
                if (auto out = findButton(&w, "退出 OA"))
                    out->click();
                return !QSettings().value("oa/automatic").toBool() && !findButton(&w, "退出 OA");
            }),
            "logout disables automatic login");
#endif
    w.close();
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    app.setOrganizationName("AIOA");
    app.setApplicationName("AIOA-UI-Tests");
    theme(app);
    QTemporaryDir dir;
    Fields f;
    try {
        require(dir.isValid() && f.load("config/fields.json"), "isolated UI test workspace");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
        testClosing(f);
        Store db(f);
        db.unlock(dir.path(), "1234");
        for (const QString &id : QStringList{"8a001", "8P002", "Other"}) {
            Record r;
            r.id = id;
            r.imported = "2020-01-01T00:00:00Z";
            if (id == "8a001")
                r.demand["申请人"] = "业务甲";
            else {
                r.customer = "业务甲";
                r.order["业务经理"] = "业务乙";
                r.demand["业务经理"] = "旧经理";
            }
            db.save(dir.path(), r, WriteMode::New, "测试");
        }
        for (int i = 0; i < 3; ++i) {
            Record r;
            r.id = QString("MGSJ-000%1").arg(i);
            r.customer = "示例 " + QString::number(i);
            if (i == 2)
                r.electric = "林予安";
            db.save(dir.path(), r, WriteMode::New, "测试");
        }
        db.saveTask(dir.path(), {{"category", "售后工作"}, {"owner", "甲"}, {"title", "现场支持"}});
        db.saveTask(dir.path(), {{"category", "售后工作"}, {"owner", "乙"}, {"title", "系统升级"}});
        db.saveTask(dir.path(), {{"category", "质量改进"}, {"owner", "甲"}, {"title", "质量跟踪"}});
        Engineers people;
        int uid = 10;
        for (auto name : QStringList{"甲", "乙", "林予安", "E", "M", "NEW"})
            people.entries[QString::number(uid++)] =
                QJsonObject{{"name", name},
                            {"owner", name},
                            {"role", name == "E"                    ? "电气"
                                     : name == "M" || name == "NEW" ? "结构"
                                                                    : ""}};
        db.saveEngineers(dir.path(), {}, people);
        Window w(f, dir.path(), true);
        w.resize(1080, 700);
        w.show();
        auto table = w.findChild<QTableView *>();
        auto query = w.findChild<QLineEdit *>("guideSearch");
        require(table && query && until([&] { return table->model()->rowCount() == 1; }) &&
                    !findButton(&w, "待指派")->isVisible() && !findButton(&w, "我的待办")->isVisible() &&
                    !w.findChild<QComboBox *>("personFilter")->isVisible(),
                "member filters hide admin-only options");
        findButton(&w, "售后工作")->click();
        for (auto list : w.findChildren<QListWidget *>())
            if (list->isVisible())
                require(list->count() == 1 && list->item(0)->data(Qt::UserRole).isNull(),
                        "member cannot view other tasks");
        findButton(&w, "指南工作")->click();
        settings(w, "返回工作台", true);
        require(table->model()->rowCount() == 3 && findButton(&w, "待指派")->isVisible(),
                "admin sees full category");
        bool version = false;
        for (auto label : w.findChildren<QLabel *>())
            version |= label->text().contains("V1.0.1.0") || label->text().contains("wzl");
        require(!version && QLocale().name() == "zh_CN" && w.windowTitle().contains("AIOA · 智能自动化办公"),
                "simplified Chinese, office title and version hidden from main view");
        for (auto title : {"售前需求", "售后工作", "优化工作"}) {
            auto page = findButton(&w, title);
            require(page, "reserved module button");
            page->click();
            require(page->isChecked() && !table->isVisible(), "review controls hidden in reserved module");
        }
        for (auto title : {"订单改进", "模块化改进", "质量改进", "生产改进"}) {
            auto b = findButton(&w, title);
            require(b, "optimization subsection available");
            b->click();
        }
        findButton(&w, "指南工作")->click();
        auto names = w.findChild<QComboBox *>("personFilter");
        names->setCurrentText("林予安");
        require(table->model()->rowCount() == 1, "name filter matches guide owners");
        findButton(&w, "售后工作")->click();
        require(names->currentIndex() == 0, "separate name filter per area");
        names->setCurrentText("甲");
        auto visibleList = [&]() -> QListWidget * {
            for (auto list : w.findChildren<QListWidget *>())
                if (list->isVisible())
                    return list;
            return nullptr;
        };
        require(visibleList() && visibleList()->count() == 1 &&
                    visibleList()->item(0)->text().contains("现场支持"),
                "after-sales name filter");
        findButton(&w, "优化工作")->click();
        findButton(&w, "质量改进")->click();
        names->setCurrentText("甲");
        require(visibleList() && visibleList()->item(0)->text().contains("质量跟踪"),
                "optimization category and name filter");
        findButton(&w, "指南工作")->click();
        require(names->currentText() == "林予安", "restore selected name");
        names->setCurrentIndex(0);
        findButton(&w, "生产问题升级")->click();
        require(table->model()->rowCount() == 0, "distinct production guide category");
        auto hasColumn = [&](const QString &name) {
            for (int i = 0; i < table->model()->columnCount(); ++i)
                if (table->model()->headerData(i, Qt::Horizontal).toString() == name)
                    return true;
            return false;
        };
        QStringList expectedProduction{
            "评审单号", "是否已升级指南", "指南或方案缺陷类", "设计问题描述（汇总）", "指南漏料",
            "设计缺陷", "结构责任人",     "电气责任人",       "工艺要求处理措施",     "要求完成时间"};
        QStringList displayed;
        for (int i = 0; i < table->model()->columnCount(); ++i)
            displayed << table->model()->headerData(i, Qt::Horizontal).toString();
        require(displayed == expectedProduction, "exact ten production columns in the requested order");
        QTimer::singleShot(50, &w, [&] {
            auto form = QApplication::activeModalWidget();
            if (!form)
                return;
            auto list = form->findChild<QListWidget *>();
            if (!list) {
                form->close();
                return;
            }
            for (auto item : list->findItems("指南漏料", Qt::MatchExactly))
                item->setCheckState(Qt::Unchecked);
            findButton(form, "应用")->click();
        });
        findButton(&w, "字段")->click();
        require(!hasColumn("指南漏料"), "member customizes view without data changes");
        findButton(&w, "指南编写")->click();
        require(hasColumn("订单数量") && hasColumn("订单金额"), "separate administrator order fields");
        findButton(&w, "生产问题升级")->click();
        require(!hasColumn("指南漏料"), "restore production view after navigating");
        bool fullSource = false;
        QTimer::singleShot(50, &w, [&] {
            auto form = QApplication::activeModalWidget();
            if (!form)
                return;
            auto list = form->findChild<QListWidget *>();
            fullSource = list && Record::productionFields().size() == 18;
            for (const auto &name : Record::productionFields())
                fullSource &= list && list->findItems(name, Qt::MatchExactly).size() == 1;
            findButton(form, "恢复默认字段")->click();
            findButton(form, "应用")->click();
        });
        findButton(&w, "字段")->click();
        require(fullSource && hasColumn("指南漏料") && table->model()->columnCount() == 10,
                "all 18 production fields are selectable and defaults can be restored");
        findButton(&w, "指南编写")->click();
        require(table->isVisible() && table->model()->rowCount() == 2 &&
                    findButton(&w, "待指派")->text().endsWith("2"),
                "new review section and counts");
        auto business = w.findChild<QLineEdit *>("businessSearch");
        auto center = [&](QWidget *widget) { return widget->mapTo(&w, widget->rect().center()).y(); };
        require(business->placeholderText() == "业务经理" && query->placeholderText() == "搜索内容" &&
                    qAbs(center(business) - center(findButton(&w, "待指派"))) < 3 &&
                    qAbs(center(names) - center(findButton(&w, "指南编写"))) < 3,
                "search and owner filters align with the two review toolbar rows");
        business->setText("业务甲");
        require(table->model()->rowCount() == 1 && table->model()->index(0, 0).data() == "8A001",
                "business matches OA applicant but not customer");
        business->setText("  乙  ");
        require(table->model()->rowCount() == 1 && table->model()->index(0, 0).data() == "8P002",
                "business matches partial order manager without an applicant");
        bool managerVisible = false;
        for (auto l : w.findChildren<QLabel *>())
            managerVisible |= l->isVisible() && l->text().contains("业务经理") && l->text().contains("业务乙");
        require(managerVisible, "details show order manager in assignment area");
        business->setText("旧经理");
        require(table->model()->rowCount() == 0, "unrelated OA manager does not override the sheet");
        business->setText("业务");
        require(table->model()->rowCount() == 2 && findButton(&w, "待指派")->text().endsWith("2"),
                "manager or applicant is sufficient and counts agree");
        business->clear();
        auto cycle = findButton(&w, "类型 · 全部");
        cycle->click();
        require(table->model()->rowCount() == 1 && table->model()->index(0, 0).data() == "8A001",
                "winding filter");
        cycle->click();
        require(table->model()->rowCount() == 1 && table->model()->index(0, 0).data() == "8P002",
                "dynamic filter");
        cycle->click();
        require(table->model()->rowCount() == 2, "all types restored");
        query->setText("8p");
        require(until([&] { return table->model()->rowCount() == 1; }) &&
                    table->model()->index(0, 0).data() == "8P002",
                "search within review type");
        query->clear();
        findButton(&w, "所有指南")->click();
        require(table->model()->rowCount() == 6, "legacy IDs remain visible");
        findButton(&w, "指南升级")->click();
        require(table->model()->rowCount() == 3, "upgrade review section");
        query->setText("0001");
        require(until([&] { return table->model()->rowCount() == 1; }) &&
                    table->model()->index(0, 0).data() == "MGSJ-0001",
                "live search");
        query->clear();
        require(until([&] { return table->model()->rowCount() == 3; }), "clear search");
        auto mine = findButton(&w, "我的待办");
        require(mine, "personal filter available");
        mine->click();
        require(table->model()->rowCount() == 1 && table->model()->index(0, 0).data() == "MGSJ-0002",
                "personal filter");
        findButton(&w, "全部")->click();
        require(!findButton(&w, "更新评审") && findButton(&w, "管理员设置"), "update moved into admin tools");
        require(findButton(&w, "编辑分工")->isEnabled(), "admin password accepted");
        table->selectAll();
        auto batch = findButton(&w, "批量指派");
        require(batch && batch->isEnabled(), "activate batch assignment");
        bool entered = false;
        QTimer::singleShot(80, &w, [&] {
            auto form = qobject_cast<QDialog *>(app.activeModalWidget());
            if (!form)
                return;
            auto boxes = form->findChildren<QComboBox *>();
            if (boxes.size() != 2) {
                form->reject();
                return;
            }
            if (boxes[0]->isEditable() || boxes[1]->isEditable() || boxes[0]->findText("M") >= 0 ||
                boxes[1]->findText("E") >= 0) {
                form->reject();
                return;
            }
            boxes[0]->setCurrentText("E");
            boxes[1]->setCurrentText("M");
            form->findChild<QCheckBox *>()->setChecked(true);
            form->findChild<QDateEdit *>()->setDate(QDate(2028, 6, 2));
            form->findChild<QDateTimeEdit *>("planStart")
                ->setDateTime(QDateTime::currentDateTime().addDays(-1));
            form->findChild<QDoubleSpinBox *>("结构用时")->setValue(3.5);
            form->findChild<QDoubleSpinBox *>("电气用时")->setValue(1.5);
            entered = true;
            findButton(form, "补上空缺")->click();
        });
        QTimer cleaner;
        QObject::connect(&cleaner, &QTimer::timeout, &w, [&] {
            if (auto box = qobject_cast<QMessageBox *>(app.activeModalWidget()))
                box->accept();
        });
        cleaner.start(40);
        batch->click();
        require(entered && until([&] { return table->model()->index(0, 4).data() == "M"; }),
                "batch writes and re-reads on UI thread");
        auto rows = db.scan(dir.path(), true).items;
        bool ok = rows.size() == 6;
        for (const auto &r : rows)
            if (r.id.startsWith("MG"))
                ok = ok && r.electric == (r.id == "MGSJ-0002" ? "林予安" : "E") && r.mechanical == "M" &&
                     r.due == "2028-06-02" && !r.plan.start.isEmpty() && r.plan.mechanicalHours == 3.5 &&
                     r.plan.electricHours == 1.5;
            else
                ok = ok && r.electric.isEmpty() && r.mechanical.isEmpty() && r.due.isEmpty();
        require(ok, "batch retains pre-assigned owners");
        table->selectRow(0);
        auto edit = findButton(&w, "编辑分工");
        require(edit && edit->isEnabled(), "single-record edit");
        QTimer::singleShot(100, &w, [&] {
            auto form = qobject_cast<QDialog *>(app.activeModalWidget());
            if (!form)
                return;
            auto boxes = form->findChildren<QComboBox *>();
            if (boxes.size() != 3) {
                form->reject();
                return;
            }
            form->findChild<QComboBox *>("requirementType")->setCurrentText("性能");
            boxes[1]->setCurrentText("NEW");
            form->findChild<QCheckBox *>("结构完成")->click();
            form->findChild<QPlainTextEdit *>()->setPlainText("测试备注");
            findButton(form, "保存")->click();
        });
        edit->click();
        require(until([&] {
                    return table->model()->index(0, 4).data() == "NEW" &&
                           table->model()->index(0, 6).data() == "性能";
                }),
                "edit persists and reloads");
        bool clockVisible = false;
        for (auto text : w.findChildren<QLabel *>())
            clockVisible |= text->text().contains("结构完成") && text->text().contains("3.5 小时");
        require(clockVisible, "clicking complete shows role completion time with the estimate");
        require(!findButton(&w, "通知")->isEnabled(), "demo never sends OA messages");
        auto notices = GuideNotice::pending(rows.first());
        require(notices.size() == 2, "pending notices for both assignees");
        // Wait for each dialog to open. Slow hosts can still be switching dialogs after a fixed delay.
        QTimer importDriver;
        QObject::connect(&importDriver, &QTimer::timeout, &w, [&] {
            auto form = app.activeModalWidget();
            if (!form)
                return;
            if (form->windowTitle() == "导入评审") {
                if (auto manual = findButton(form, "手动添加"))
                    manual->click();
                else
                    form->close();
                return;
            }
            if (form->windowTitle() != "手动添加评审")
                return;
            importDriver.stop();
            auto fields = form->findChildren<QLineEdit *>(QString(), Qt::FindDirectChildrenOnly);
            auto save = findButton(form, "保存");
            if (fields.size() < 2 || !save) {
                form->close();
                return;
            }
            fields.first()->setText("8p-003");
            save->click();
        });
        importDriver.start(30);
        settings(w, "导入评审");
        importDriver.stop();
        require(until([&] {
                    return findButton(&w, "指南编写")->isChecked() && table->model()->rowCount() == 3 &&
                           table->currentIndex().data().toString() == "8P-003";
                }),
                "new record opens in matching category");
        bool checked = false, invalidated = false;
        QTimer pasteDriver;
        QObject::connect(&pasteDriver, &QTimer::timeout, &w, [&] {
            auto modal = QApplication::activeModalWidget();
            if (!modal)
                return;
            if (modal->windowTitle() == "导入评审") {
                if (auto b = findButton(modal, "从 Excel/WPS 粘贴"))
                    b->click();
                else
                    modal->close();
                return;
            }
            if (modal->windowTitle() != "从 Excel/WPS 粘贴")
                return;
            pasteDriver.stop();
            auto area = modal->findChild<QPlainTextEdit *>("sheetCells");
            auto button = findButton(modal, "确认导入");
            auto preview = findButton(modal, "检查数据");
            auto summary = modal->findChild<QLabel *>("pasteSummary");
            if (!area || !button || !preview || !summary) {
                modal->close();
                return;
            }
            area->setPlainText("技术要求\t客户名称\n8P-004\t示例客户");
            checked = !button->isEnabled();
            preview->click();
            checked &= button->isEnabled() && summary->text().contains("建单明细");
            area->setPlainText("技术要求\t客户名称\n8P-005\t示例客户");
            invalidated = !button->isEnabled();
            preview->click();
            if (button->isEnabled())
                button->click();
            else
                modal->close();
        });
        pasteDriver.start(30);
        settings(w, "导入评审");
        pasteDriver.stop();
        require(checked && invalidated, "preview and recheck required before importing pasted rows");
        require(until([&] { return table->currentIndex().data().toString() == "8P-005"; }),
                "confirming the preview imports only the final text");
        require(!w.grab().isNull(), "Qt window renders");
        cleaner.stop();
        w.close();
        testGuideTools(f);
        testLocalSheets(f);
        testDelivery(f);
        return 0;
    } catch (const QString &e) {
        std::cerr << "FAIL " << e.toStdString() << std::endl;
        return 1;
    }
}
