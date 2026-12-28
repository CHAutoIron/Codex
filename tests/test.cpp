#include "analysis.h"
#include "mockoa.h"
#include "notification.h"
#include "endpoints.h"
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
void timingAndAnalysis(const Fields &fields) {
    QTemporaryDir dir;
    Store db(fields);
    db.unlock(dir.path(), "1234");
    auto time = [](int day) {
        return QDateTime(QDate(2026, 2, day), QTime(10, 33, 21)).toUTC().toString(Qt::ISODateWithMs);
    };
    Record a;
    a.id = "8A01-001";
    a.order = {{"技术要求", a.id}, {"订单金额", "￥1,200.25"}};
    a.due = "2026-02-03";
    a = db.save(dir.path(), a, WriteMode::SyncSheet, "测试");
    check(a.field("订单金额") == "￥1,200.25" &&
              db.scan(dir.path(), true).items.first().field("订单金额") == a.field("订单金额"),
          "protecting an amount leaves the returned record and reload consistent");
    check(a.fromOrders, "order source tracked independently from review type");
    WorkPlan plan{time(1), 3.5, 4.25};
    check(a.fillVacancies("甲", "乙", {}, plan) && !a.fillVacancies("乙", "甲", {}, {time(2), 1, 2}),
          "batch never replaces existing plans");
    a = db.save(dir.path(), a, WriteMode::EditGuide, "测试");
    a.eDone = a.mDone = true;
    a.electricFinished = time(3);
    a.mechanicalFinished = time(4);
    a = db.save(dir.path(), a, WriteMode::EditGuide, "测试");
    auto read = db.scan(dir.path(), true).items.first();
    check(read.plan.start == time(1) && read.plan.mechanicalHours == 4.25 && read.plan.electricHours == 3.5 &&
              read.electricFinished == time(3) && read.mechanicalFinished == time(4),
          "start, estimates and independent click times survive reload");
    a.note = "备注";
    a = db.save(dir.path(), a, WriteMode::EditGuide, "测试");
    check(a.electricFinished == time(3) && a.mechanicalFinished == time(4),
          "unrelated edits do not retime completion");
    auto legacy = a.json();
    legacy["schema"] = 2;
    auto guide = legacy["指南"].toObject();
    guide.remove("来自建单明细");
    guide["需求类型"] = "动态";
    legacy["指南"] = guide;
    check(fields.parse(legacy).requirement() == "性能" && fields.parse(legacy).fromOrders,
          "legacy manual performance and hardware provenance restored");
    guide["需求类型"] = "绕组";
    legacy["指南"] = guide;
    check(fields.parse(legacy).requirement() == "绕线", "legacy winding selection retained");

    Record manual;
    manual.id = "8P01-002";
    manual.due = a.due;
    manual.electric = manual.mechanical = "甲";
    manual.demand["订单金额"] = "75.50";
    Record issue;
    issue.id = "SCWT-123";
    issue.demand = {{"评审信息", "示例：" + a.id}, {"订单金额", "1200.25"}};
    issue.mechanical = "乙、丙";
    issue.due = "2026-02-12";
    Record historical;
    historical.id = "MGSJ-011";
    historical.mechanical = "甲";
    historical.mDone = true;
    historical.due = "2026-02-01";
    historical.demand["订单金额"] = "待确认";
    auto today = QDate(2026, 2, 10);
    auto stats = WorkAnalysis::calculate({issue, manual, a, historical}, {}, today);
    const auto team = stats.team;
    check(team.orders.count == 1 && team.orders.cents == 120025 && team.all.count == 4 &&
              team.all.cents == 127575 && team.all.priced == 2 && team.all.invalidAmounts == 1,
          "team counts all guides, order subset and deduplicated amounts");
    check(team.orders.late == 1 && team.all.evaluated == 2 && team.all.late == 2 && team.all.unknown == 1,
          "unknown timestamps and not yet due work excluded from rates");
    auto one = stats.people.value("甲"), two = stats.people.value("乙");
    check(one.orders.rate().startsWith("0.0%") && two.orders.rate().startsWith("100.0%") &&
              one.all.rate().startsWith("50.0%") && one.all.electrical == 3.5 && two.all.structural == 4.25,
          "each engineer evaluated on their own role; due date inclusive");
    check(one.all.count == 3 && two.all.cents == 120025 && stats.people.value("丙").all.count == 1 &&
              stats.people.value("丙").all.rate() == "—",
          "dual-role, multi-owner and empty denominator");
    auto perf = WorkAnalysis::calculate({a, manual}, "性能", today);
    check(perf.team.orders.count == 0 && perf.team.all.count == 1 && perf.team.all.cents == 7550 &&
              WorkAnalysis::calculate({a, manual}, "绕线", today).team.all.count == 1,
          "type filters do not turn manual guides into orders");
    auto invalid = a;
    invalid.plan.start = time(5);
    rejects([&] { db.save(dir.path(), invalid, WriteMode::EditGuide, "测试"); },
            "start after a completed role is rejected");
    auto partial = a;
    partial.plan = {};
    partial.mDone = false;
    partial.mechanicalFinished.clear();
    check(partial.fillVacancies({}, {}, {}, {time(6), 1, 4}) && partial.plan.start.isEmpty() &&
              !partial.plan.electricHours && partial.plan.mechanicalHours == 4,
          "batch preserves the timeline of a partly completed guide");
    a.eDone = false;
    a = db.save(dir.path(), a, WriteMode::EditGuide, "测试");
    check(a.electricFinished.isEmpty() && a.mechanicalFinished == time(4),
          "clearing one completion preserves the other");
    Record sync;
    sync.id = a.id;
    sync.order = {{"订单状态", "备料"}};
    auto autoDone = db.save(dir.path(), sync, WriteMode::SyncSheet, "测试");
    check(autoDone.eDone && autoDone.electricFinished.isEmpty() && autoDone.plan.electricHours == 3.5,
          "automatic order completion never invents a click");
    sync.order["订单状态"] = "指南";
    auto reset = db.save(dir.path(), sync, WriteMode::SyncSheet, "测试");
    check(!reset.mDone && reset.mechanicalFinished.isEmpty(),
          "reopened order has no stale completion timestamp");
}
void sharedGuideChanges(const Fields &fields) {
    QTemporaryDir tmp;
    const auto dir = tmp.path();
    Store admin(fields), reader(fields);
    admin.unlock(dir, "1234");
    Engineers roster;
    roster.addManual(" 张测试 ", "结构");
    roster.addManual("乙", "电气", "112");
    rejects([&] { roster.addManual("乙", "结构"); }, "manual duplicate name refused");
    rejects([&] { roster.addManual("甲", "电气", "112"); }, "manual duplicate id refused");
    rejects([&] { roster.addManual("甲、乙", "电气"); }, "manual names cannot contain multiple recipients");
    rejects([&] { reader.saveEngineers(dir, {}, roster); }, "adding members requires admin");
    admin.saveEngineers(dir, {}, roster);
    auto staff = reader.scan(dir, true).engineers;
    check(staff.names("结构") == QStringList{"张测试"} && staff.names("电气") == QStringList{"乙"} &&
              staff.owner("张测试", "234") == "张测试" && staff.owner("乙", "777").isEmpty(),
          "manual roster shared by role, id takes precedence");
    Letter letter;
    letter.title = "测试";
    letter.body = "本地测试";
    letter.recipients = QStringList{"张测试", "乙"};
    admin.post(dir, letter, staff, "测试");
    Mailbox mailbox;
    check(mailbox.receive(dir, "234", "张测试").size() == 1 && mailbox.receive(dir, "112", "乙").size() == 1 &&
              mailbox.receive(dir, "777", "乙").isEmpty(),
          "manual recipients by name or verified id");
    auto synced = staff.withDepartment({{"321", "新成员"}});
    check(synced.names().size() == 3 && synced.names("结构") == staff.names("结构"),
          "OA refresh keeps manual entries");
    auto bound = synced.withDepartment({{"234", "张测试"}});
    check(bound.names().size() == 2 && bound.entries.contains("234") &&
              bound.names("结构") == staff.names("结构") && bound.owner("张测试", "235").isEmpty(),
          "unique OA name binds id and keeps manual role");
    rejects([&] { staff.withDepartment({{"12", "张测试"}, {"13", "张测试"}}); },
            "ambiguous automatic binding refused");
    Record r;
    r.id = "8A-799";
    r.order = {{"订单状态", "指南"}};
    r.due = QDate::currentDate().addDays(-1).toString(Qt::ISODate);
    r = admin.save(dir, r, WriteMode::SyncSheet, "测试");
    auto start = QDateTime::currentDateTimeUtc().addDays(-2).toString(Qt::ISODateWithMs);
    r.plan = {start, 1.5, 2.25};
    check(r.awaitingDispatch && r.field("指南预计用时") == "3.75 小时", "automatic guide estimate from roles");
    r.plan.guideHours = 6.25;
    r.mDone = true;
    r = admin.save(dir, r, WriteMode::EditGuide, "测试");
    auto partial = r;
    check(!partial.mechanicalFinished.isEmpty() && partial.fillVacancies("乙", "张测试") &&
              partial.mechanical.isEmpty() && partial.state() == "编写中",
          "batch skips unassigned completed role");
    r.eDone = true;
    r = admin.save(dir, r, WriteMode::EditGuide, "测试");
    r = reader.scan(dir, true).items.first();
    check(!r.awaitingDispatch && r.state() == "已完成" && r.mechanical.isEmpty() && r.electric.isEmpty() &&
              !r.field("指南完成时间").isEmpty() && r.mechanicalFinished == partial.mechanicalFinished &&
              r.plan.start == start && r.field("指南预计用时") == "6.25 小时",
          "unassigned order completion recorded with estimate and timestamps");
    auto stats = WorkAnalysis::calculate({r}, {}, QDate::currentDate());
    check(stats.team.orders.late == 1 && stats.people.isEmpty(),
          "unassigned completion contributes only to team");
    auto form = r;
    form.opinions = {{"订单组长初审", "旧"}, {"二次修改注释", "旧"}};
    auto refresh = [&] { return admin.save(dir, form, WriteMode::UpdateExisting, "测试"); };
    refresh();
    form.opinions = {{"订单组长初审", "新"}, {"二次修改注释", "新"}};
    auto alert = refresh();
    check(alert.initialChanged && alert.commentChanged, "both alert kinds ready to ignore");
    rejects([&] { reader.save(dir, alert, WriteMode::IgnoreChange, "成员"); }, "only admin can ignore");
    rejects([&] { admin.save(dir, r, WriteMode::IgnoreChange, "管理员"); }, "stale ignore refused");
    auto ignored = admin.save(dir, alert, WriteMode::IgnoreChange, "管理员");
    check(!ignored.hasChanges() && ignored.electricFinished == r.electricFinished &&
              ignored.mechanicalFinished == r.mechanicalFinished && ignored.plan.guideHours == 6.25 &&
              ignored.due == r.due && ignored.opinions == alert.opinions &&
              ignored.history.last().toObject().value("action").toString().contains("忽略") &&
              mailbox.receive(dir, "112", "乙", true).size() == 1,
          "ignoring preserves work and opinions with no new notice");
    check(!refresh().hasChanges(), "same form does not relight ignored reminder");
    form.opinions["二次修改注释"] = "再次更新";
    check(refresh().commentChanged, "future changes alert again");
}
void localWorkbooks(const Fields &fields) {
    check(Endpoints::defaultWorkspace() ==
              "//192.168.2.36/产品开发中心/电机产品线/A_9产品支持组工作记录/3 售中工作/绕线组工作目录",
          "default network workspace retains spaces and UNC prefix");
    QTemporaryDir source, workspace;
    Store db(fields);
    db.unlock(workspace.path(), "1234");
    auto original = bytes("tests/guides.xlsx");
    const auto file = source.filePath("自定义 表名.XLSX");
    check(QFile::copy("tests/guides.xlsx", file), "renamed local workbook with a non-ASCII path");
    auto load = [&](Sheet sheet) { return db.importFile(file, workspace.path(), "测试", sheet); };
    auto orders = load(Sheet::Orders);
    check(orders.saved == 1 && db.scan(workspace.path()).items.first().id == "MG-001",
          "explicit local order import reads only the hardware worksheet");
    auto production = load(Sheet::Production);
    check(production.saved == 2 && db.scan(workspace.path()).items.size() == 3,
          "explicit local production import reads only the process worksheet");
    check(load(Sheet::Production).saved == 0 && load(Sheet::Orders).saved == 0 &&
              db.scan(workspace.path()).items.size() == 3 && original == bytes(file),
          "reimport does not duplicate tasks or rewrite the selected workbook");
    const auto missing = source.filePath("missing.xlsx");
    rejects([&] { db.importFile(missing, workspace.path(), "测试", Sheet::Orders); },
            "missing local workbook is rejected");
    auto bad = source.filePath("bad.xlsx");
    check(QFile::copy("examples/loadForm.json", bad), "invalid local workbook fixture");
    rejects([&] { db.importFile(bad, workspace.path(), "测试", Sheet::Production); },
            "renaming JSON to XLSX does not import JSON records");
    check(db.scan(workspace.path()).items.size() == 3, "failed local imports leave workspace intact");
    auto problem = Workbook::contentProblem(R"({"detail":"sensitive"})");
    check(problem.contains("JSON") && !problem.contains("sensitive"),
          "renamed JSON produces a local format diagnostic without file contents");
}
void workbookFormats(const Fields &fields) {
    const auto data = bytes("tests/guides.xlsx");
    check(Workbook::contentProblem({}).contains("为空") &&
              Workbook::contentProblem("<html>login</html>").contains("网页") &&
              Workbook::contentProblem(QByteArray::fromHex("d0cf11e0a1b11ae1")).contains("Office"),
          "empty, HTML and legacy or protected Office files have separate diagnostics");
    const auto unknown = Workbook::contentProblem("not-a-workbook");
    check(unknown.contains("14 字节") && !unknown.contains("32 MB") && !unknown.contains("令牌") &&
              !unknown.contains("not-a-workbook") &&
              Workbook::contentProblem(QByteArray(Workbook::maxBytes + 1, 'a')).contains("32 MB"),
          "file signature failures do not claim that the file is oversized or disclose contents");
    check(Workbook::read(QByteArray("\xef\xbb\xbf\r\n ") + data, Sheet::Orders).rows.size() ==
              Workbook::read(data, Sheet::Orders).rows.size(),
          "UTF-8 BOM and leading whitespace before a workbook are accepted");
    QTemporaryDir dir;
    Store db(fields);
    db.unlock(dir.path(), "1234");
    rejects([&] { db.importFile("~$test.xlsx", dir.path(), "测试"); }, "reject Excel lock files");
    const auto orders =
        Workbook::fromCells("客户名称\t技术要求\t\"指南最晚\n下发日期\"\t业务经理\t订单状态\t说明\r\n"
                            "甲厂\t8A-101\t2026/3/2\t业务甲\t指南\t\"双引号\"\"和制表符\t及\n换行\"\r\n"
                            "乙厂\t8A-101\t\t\t\t\r\n未填\t\t\t\t\t\r\n");
    check(orders.rows.size() == 2 && orders.issues.size() == 1 &&
              orders.rows.first().record.due == "2026-03-02" &&
              orders.rows.first().record.order["说明"] == "双引号\"和制表符\t及\n换行" &&
              orders.rows.first().record.businessManager() == "业务甲",
          "pasted orders support multiline headers, quotes, empty columns and dates");
    auto first = db.importRows(orders, dir.path(), "测试");
    check(first.saved == 1 && first.skipped == 1 && db.importRows(orders, dir.path(), "测试").saved == 0 &&
              db.scan(dir.path()).items.size() == 1,
          "pasted rows use the same merge and deduplication rules");
    auto production = Workbook::fromCells("生产订单号\t评审信息\t序列号\t结构责任人\t电气责任人\t要求完成时间\n"
                                          "MO001\t8P-001\t0002\t张甲\t李乙\t2027-03-06");
    const auto &row = production.rows.first().record;
    check(row.id == "SCWT-MO001-0002" && row.mechanical == "张甲" && row.electric == "李乙" &&
              row.due == "2027-03-06",
          "pasted production rows keep serial numbers, engineers and deadlines");
    rejects([] { Workbook::fromCells("错误表头\t内容\n测试\t123"); }, "reject unrelated clipboard data");
    rejects([] { Workbook::fromCells("技术要求\t客户名称\n8A-101\t\"未闭合"); }, "reject partial cells");
    rejects([] { Workbook::fromCells("技术要求\t客户名称\n8A-101"); }, "reject misaligned pasted data");
    Store guest(fields);
    rejects([&] { guest.importRows(orders, dir.path(), "测试"); }, "members cannot write clipboard imports");
}
void productionReviews(const Fields &fields) {
    Record a;
    a.id = "SCWT-MO100-001";
    a.mechanical = "示例甲";
    a.demand = {{"生产订单号", "MO100"}, {"序列号", "001"}, {"评审信息", "示例料号.ZN.001：8A01-20260101-011"}};
    check(a.field("评审单号") == "8A01-20260101-011" && a.requirement() == "绕线" &&
              a.field("评审信息").startsWith("示例料号") && a.category() == ReviewType::Production,
          "production display extracts the review and retains the original reference");
    check(a.json()["评审单号"] == a.id && fields.parse(a.json()).reviewNumber() == a.reviewNumber(),
          "existing workspace format retains its production identity");
    auto n = GuideNotice::pending(a).first();
    check(n.reviewId == a.id && n.title().contains(a.reviewNumber()) && n.content().contains(a.reviewNumber()),
          "production notification displays the review but retains its task key");
    Record b = a;
    b.demand["评审信息"] = "型号 :  8p02-20260202-007  ";
    check(b.reviewNumber() == "8P02-20260202-007" && b.requirement() == "性能",
          "ASCII colon and lower case are normalized");
    b.demand["评审信息"] = "MGSJQ-202603-0030";
    check(b.reviewNumber() == "MGSJQ-202603-0030" && b.requirement() == "绕线", "plain upgrade reference");
    b.demand["评审信息"] = "26AN8AXX.ZN.001";
    check(b.reviewNumber().isEmpty() && b.requirement().isEmpty(), "material code is not a review");
    b.demand["评审信息"] = "型号：";
    check(b.reviewNumber().isEmpty(), "empty reference does not expose the internal identifier");
    QTemporaryDir tmp;
    Store store(fields);
    store.unlock(tmp.path(), "1234");
    b = a;
    b.id = "SCWT-MO100-002";
    b.demand["序列号"] = "002";
    Workbook book;
    book.rows = {{3, a}, {4, b}};
    auto initial = store.importRows(book, tmp.path(), "测试");
    auto second = store.importRows(book, tmp.path(), "测试");
    check(initial.saved == 2 && second.skipped == 2 && store.scan(tmp.path()).items.size() == 2,
          "two serial numbers for one review remain independent after reimport");
    a.demand["评审信息"] = "型号：PD01-20260801-011";
    auto updated = store.save(tmp.path(), a, WriteMode::SyncSheet, "测试");
    check(updated.reviewNumber() == "PD01-20260801-011" && updated.id == a.id &&
              store.scan(tmp.path()).items.size() == 2,
          "corrected review number does not create an additional task");
}
void initialReviews(const Fields &fields) {
    QTemporaryDir tmp;
    const auto path = tmp.path();
    Store db(fields), member(fields);
    db.unlock(path, "1234");
    Record record;
    record.id = "8P-40";
    record.note = "交接";
    record.electric = "甲";
    record.mechanical = "乙";
    record.eDone = record.mDone = true;
    record.due = "2025-01-01";
    db.save(path, record, WriteMode::New, "管理员");
    auto form = QJsonDocument::fromJson(R"({
        "tableInfo":{"main":{"fieldinfomap":{"91001":{"fieldlabel":"订单组长初审意见"}}}},
        "maindata":{"field8752":{"value":"8P-40"},"field91001":{"value":"<p>第一次  初审</p>"}}})")
                    .object();
    auto current = fields.parse(form, "711", record.id);
    auto sync = [&](const Record &r) { return db.save(path, r, WriteMode::UpdateExisting, "管理员"); };
    check(current.initialOpinion() == "第一次 初审" && !sync(current).initialChanged,
          "first form fetch establishes the initial review baseline");
    current.opinions["订单组长初审"] = "第一次  初审 ";
    current.opinions["订单组长二次审核"] = "已更新";
    check(!sync(current).initialChanged, "spacing and second review changes ignored");
    current.opinions["订单组长初审"] = "改动";
    auto changed = sync(current);
    check(changed.initialChanged && changed.previousInitial == "第一次 初审" && changed.eDone &&
              changed.mDone && changed.note == record.note,
          "initial review change preserves guide state");
    auto next = sync(current);
    check(member.scan(path, true).items.first().initialChanged &&
              next.previousInitial == changed.previousInitial,
          "unresolved changes survive repeat refresh and member reload");
    auto notices = GuideNotice::pending(next, true);
    check(notices.size() == 2 && notices.first().content().contains("初审") &&
              GuideNotice::pending(next).isEmpty(),
          "upgrade reminder reaches both assigned owners even when marked done");
    rejects([&] { member.save(path, next, WriteMode::ReminderSent, {}); }, "members cannot clear alerts");
    rejects([&] { db.save(path, changed, WriteMode::ReminderSent, {}); }, "stale resolution rejected");
    next.due = QDate::currentDate().addDays(-1).toString(Qt::ISODate);
    rejects([&] { db.save(path, next, WriteMode::ReopenGuide, {}); }, "past reopen deadline rejected");
    next.due = QDate::currentDate().addDays(10).toString(Qt::ISODate);
    auto reopened = db.save(path, next, WriteMode::ReopenGuide, "管理员");
    check(reopened.manualDue && reopened.due == next.due && !reopened.eDone && !reopened.mDone &&
              !reopened.initialChanged && reopened.note == record.note && reopened.reopened &&
              reopened.electric == "甲" && reopened.mechanical == "乙",
          "reopen resets both roles without losing owners");
    check(!sync(current).initialChanged, "handled change stays cleared on next refresh");
    auto incomplete = current;
    incomplete.opinions.remove("订单组长初审");
    rejects([&] { sync(incomplete); }, "missing field cannot overwrite a known initial review");
    current.opinions["订单组长初审"] = "";
    auto cleared = sync(current);
    check(cleared.initialChanged && cleared.previousInitial == "改动", "cleared initial opinion alerts");
    auto resolved = db.save(path, cleared, WriteMode::ReminderSent, "管理员");
    check(!resolved.initialChanged && resolved.due == next.due, "sent reminder preserves current deadline");
    current.id = "8P-removed";
    rejects([&] { sync(current); }, "batch refresh never recreates removed records");
    auto upgrade = fields.parse(QJsonDocument::fromJson(R"({"maindata":{"field10433":{"value":"MGSJ-42"},
                  "field10798":{"value":"升级意见"}}})")
                                    .object(),
                                "712");
    check(upgrade.initialOpinion() == "升级意见", "upgrade field 10798 is the initial opinion");
    auto legacy = upgrade;
    legacy.opinions = {};
    legacy.demand["组长初审意见"] = "旧意见";
    db.save(path, legacy, WriteMode::New, "管理员");
    auto alert = sync(upgrade);
    check(alert.previousInitial == "旧意见" && alert.initialChanged, "legacy demand initial review detected");
    alert.due = next.due;
    db.save(path, alert, WriteMode::ReopenGuide, "管理员");
    check(sync(upgrade).category() == ReviewType::New && db.scan(path, true).items.size() == 2,
          "reopened upgrade stays in writing after refresh with no duplicate");
}
void professionalChanges(const Fields &fields) {
    QTemporaryDir root;
    Store db(fields);
    db.unlock(root.path(), "1234");
    auto obj = QJsonDocument::fromJson(R"({
        "maindata":{"field10433":{"value":"MGSJQ-11"},"field10800":{"value":"原电气"},
        "field10801":{"value":"原结构"},"field10798":{"value":"旧初审"}}})").object();
    auto save = [&](WriteMode mode = WriteMode::UpdateExisting) {
        return db.save(root.path(), fields.parse(obj, "777"), mode, "测试");
    };
    const auto baseline = save(WriteMode::RefreshOA);
    check(!baseline.hasChanges() && baseline.category() == ReviewType::Upgrade &&
              batchReview(baseline.id), "first MGSJ form is a baseline and stays in upgrades");
    auto data = obj.value("maindata").toObject();
    data["field10800"] = QJsonObject{{"value", " <p>原电气</p> "}};
    data.remove("field10801");
    obj["maindata"] = data;
    auto r = save();
    check(!r.hasChanges() && r.opinions["结构负责人意见"] == "原结构",
          "formatting and a missing professional opinion do not trigger a change or erase text");
    data["field10800"] = QJsonObject{{"value", "改电气"}};
    obj["maindata"] = data;
    r = save();
    check(r.hasChanges() && r.changeTitle() == "电气负责人意见" &&
              r.previousRoles.value("电气负责人意见") == "原电气", "electrical change in isolation");
    data["field10800"] = QJsonObject{{"value", "再改电气"}};
    data["field10801"] = QJsonObject{{"value", ""}};
    data["field10798"] = QJsonObject{{"value", "新初审"}};
    obj["maindata"] = data;
    save();
    r = db.scan(root.path(), true).items.first();
    check(r.previousRoles.value("电气负责人意见") == "原电气" &&
              r.previousRoles.value("结构负责人意见") == "原结构" &&
              r.opinions["结构负责人意见"] == "" && r.initialChanged,
          "pending changes retain the first baseline and survive an explicit clear and disk reload");
    auto cleared = db.save(root.path(), r, WriteMode::IgnoreChange, "测试");
    check(!cleared.hasChanges() && !save().hasChanges(), "ignore clears professional changes until next edit");
    data["field10801"] = QJsonObject{{"value", "重新填写"}};
    obj["maindata"] = data;
    r = save();
    check(r.hasChanges() && r.changeTitle() == "结构负责人意见" &&
              r.previousRoles.contains("结构负责人意见"), "structural change from blank is tracked");
    Record production;
    production.id = "SCWT-111";
    production.demand = {{"评审信息", "型号：MGSJQ-11"}, {"序列号", "1"}};
    db.save(root.path(), production, WriteMode::New, "测试");
    auto input = fields.parse(obj, "777");
    auto linked = db.save(root.path(), input, WriteMode::UpdateExisting, "测试", production.id);
    check(linked.id == production.id && linked.reviewNumber() == input.id && linked.demand["序列号"] == "1" &&
              linked.requestId == "777" && db.scan(root.path(), true).items.size() == 2,
          "single linked production refresh preserves the original row and worksheet fields");
    input.id = "8A-123";
    rejects([&] { db.save(root.path(), input, WriteMode::UpdateExisting, "测试", production.id); },
            "production reference mismatch rejected");
}
void commentsAndMail(const Fields &fields) {
    QTemporaryDir tmp;
    auto dir = tmp.path();
    Store admin(fields), member(fields);
    admin.unlock(dir, "1234");
    Record pd;
    pd.id = "pd-42";
    check(pd.category() == ReviewType::New && pd.requirement() == "绕线" && batchReview(pd.id) &&
              batchReview("8A1") && batchReview("8p2") && !batchReview("MG-12") && batchReview("mgsjQ-123") &&
              !batchReview("SCWT-8A"),
          "batch refresh includes 8A, 8P, PD and MGSJ but not MG- or production keys");
    pd.kind = "性能";
    check(pd.requirement() == "性能", "manual type overrides PD default");
    auto obj = QJsonDocument::fromJson(R"({"tableInfo":{"main":{"fieldinfomap":{
    "111":{"fieldlabel":"已与研发确认信息内容"},"112":{"fieldlabel":"行业特殊需求"},
    "113":{"fieldlabel":"二次修改注释："},"114":{"fieldlabel":"订单组长初审"}}}},
    "maindata":{"field8752":{"value":"PD-42"},"field111":{"value":"已核对"},
    "field112":{"value":"特殊要求"},"field113":{"value":"注释一"},"field114":{"value":"意见一"}}})")
                   .object();
    auto record = fields.parse(obj, "101");
    check(record.opinions["已与研发确认信息内容"] == "已核对" &&
              record.opinions["行业特殊需求"] == "特殊要求" && record.revisionComment() == "注释一" &&
              !record.demand.contains("行业特殊需求"),
          "supplementary opinion labels parsed");
    record.electric = "甲";
    record.mechanical = "乙";
    auto baseline = admin.save(dir, record, WriteMode::RefreshOA, "A");
    check(!baseline.hasChanges(), "initial comment has no alert");
    auto update = [&] { return admin.save(dir, record, WriteMode::UpdateExisting, "A"); };
    record.opinions["二次修改注释"] = "注释二";
    auto next = update();
    check(next.hasChanges() && !next.initialChanged && next.previousComment == "注释一" &&
              GuideNotice::pending(next, true).first().content().contains("二次修改注释"),
          "comment-only reminder");
    record.opinions.remove("二次修改注释");
    auto missing = update();
    check(missing.revisionComment() == "注释二" && missing.commentChanged,
          "missing comment preserves existing value and pending alert");
    record.opinions["二次修改注释"] = "";
    record.opinions["订单组长初审"] = "意见二";
    next = update();
    check(next.commentChanged && next.initialChanged && next.previousComment == "注释一" &&
              next.previousInitial == "意见一" && next.revisionComment().isEmpty(),
          "both changes including explicit clear survive reload");
    Letter note;
    note.title = "任务安排";
    note.body = "检查参数";
    note.recipients = QStringList{"甲", "乙"};
    Engineers staff;
    staff.entries["101"] = QJsonObject{{"name", "甲"}, {"owner", "甲"}, {"role", "电气"}};
    admin.saveEngineers(dir, {}, staff);
    rejects([&] { member.post(dir, note, staff, "成员"); }, "only administrators may send");
    rejects([&] { admin.post(dir, note, staff, "A", baseline); }, "stale assignment cannot notify");
    rejects([&] { admin.post(dir, note, {}, "A"); }, "staff changes invalidate stale recipients");
    admin.post(dir, note, staff, "A", next);
    Mailbox box;
    auto letters = box.receive(dir, "101", "甲");
    check(letters.size() == 1 && !letters.first().read && letters.first().body == "检查参数" &&
              letters.first().review == next.id && box.receive(dir, "102", "甲").isEmpty(),
          "offline message bound to staff ID");
    check(box.receive(dir, "102", "乙").size() == 1 && box.receive(dir, "103", "丙").isEmpty(),
          "unlisted assignee by name and unrelated person excluded");
    Mailbox::markRead(dir, "101", {letters.first().id});
    Mailbox restarted;
    check(restarted.receive(dir, "101", "甲").first().read && !box.receive(dir, "102", "乙").first().read,
          "read receipts survive restart and are per recipient");
    admin.post(dir, note, staff, "A");
    check(!box.receive(dir, "101", "甲").first().read && box.receive(dir, "101", "甲").size() == 2,
          "subsequent messages appear without modifying tasks");
    auto cleared = admin.save(dir, next, WriteMode::ReminderSent, "A");
    check(!cleared.hasChanges() && !update().hasChanges(), "processing clears both change flags");
}
void records(const Fields &fields, QJsonObject raw) {
    check(reviewType(" 8a001 ") == ReviewType::New && reviewType("8P-001") == ReviewType::New &&
              reviewType("mgABC") == ReviewType::Other && reviewType("MG-123") == ReviewType::New &&
              reviewType("mgsjq-1") == ReviewType::Upgrade && reviewType("XMG-123") == ReviewType::Other &&
              reviewType("812345") == ReviewType::Other,
          "review prefix classification");
    auto r = fields.parse(raw);
    check(r.id == mark && r.customer == "示例科技" && r.requestId == "812345",
          "loadForm id and customer from browser control");
    check(r.demand.value("主机形式") == "M4单主机" &&
              r.demand.value("测试功能") == "绝缘、匝间、未映射编码：99",
          "selection codes and unknown values");
    check(r.opinions.size() == 5 && r.opinions.value("电气负责人意见") == "检查工装\n确认 5 < 10",
          "five roles and HTML conversion");
    check(!r.demand.contains("申请人") && !r.demand.contains("电气负责人意见") &&
              r.demand.value("技术附件").toArray().at(0) == "图纸_A.pdf",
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
    check(vacant.fillVacancies("", "", "2027-05-01") && !vacant.fillVacancies("", "", "2027-06-01") &&
              vacant.due == "2027-05-01",
          "batch deadlines fill only missing dates");
    vacant.due.clear();
    vacant.mDone = true;
    check(!vacant.fillVacancies("", "", "2027-05-01") && GuideNotice::pending(vacant).isEmpty(),
          "completed assignments receive neither deadline nor notice");
    QTemporaryDir dir;
    check(dir.isValid(), "temporary workspace");
    Store a(fields), b(fields);
    auto p = dir.path();
    a.unlock(p, "1234");
    b.unlock(p, "1234");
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
    b.checkRevision(p, next);
    rejects([&] { b.checkRevision(p, other); }, "stale assignment blocked before sending");
    auto messages = GuideNotice::pending(next);
    check(messages.size() == 1 && messages.first().person == "Kai" &&
              messages.first().content().contains("结构") && messages.first().content().contains(next.due) &&
              !messages.first().content().contains(next.note),
          "only pending role and necessary details");
    auto both = next;
    both.eDone = false;
    check(GuideNotice::pending(both).size() == 2, "two distinct recipients");
    both.mechanical = both.electric;
    auto combined = GuideNotice::pending(both);
    check(combined.size() == 1 && combined.first().roles == "电气、结构",
          "same recipient gets a single message");
    other.mechanical = "Hana";
    rejects([&] { b.save(p, other, WriteMode::EditGuide, "Dana"); }, "stale concurrent writer blocked");
    r.demand.insert("new", "updated");
    auto fresh = b.save(p, r, WriteMode::RefreshOA, "Dana");
    check(fresh.imported == added.imported && fresh.electric == "Alex" && fresh.mechanical == "Kai" &&
              fresh.eDone && fresh.note == "waiting" && fresh.history.size() == 3 &&
              fresh.demand.contains("new"),
          "OA refresh preserves initial import and assignments");
    check(fresh.mine("Kai") && !fresh.mine("Alex") && fresh.overdue() && fresh.state() == "编写中",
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
    a.exportFile(p, name, {done}, false);
    check(QJsonDocument::fromJson(bytes(name)).array().size() == 1 && !bytes(name).contains("sessionkey"),
          "only selected records exported");
    QTemporaryDir clone;
    b.unlock(clone.path(), "1234");
    auto copy = b.importFile(name, clone.path(), "Admin");
    check(copy.saved == 1 && b.scan(clone.path()).items.first().mechanical == "Kai",
          "round trip backup with assignments");
    check(a.exportFile(p, p + "/ai.jsonl", {done, Record{}}, true) == 1 &&
              !bytes(p + "/ai.jsonl").contains("Kai"),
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
void upgrades(const Fields &fields) {
    auto form = QJsonDocument::fromJson(R"({
        "params":{"requestid":710},
        "maindata":{
            "field10433":{"value":"MGSJQ-202612-0001"},
            "field16919":{"specialobj":[{"name":"8P-001"}]},
            "field10441":{"value":"1"},"field10446":{"value":"3"},"field10451":{"value":"0"},
            "field16920":{"value":"原状"},"field16921":{"value":"效果"},
            "field30954":{"specialobj":[{"name":"示例工厂"}]},"field10801":{"value":"检查"},
            "field10455":{"specialobj":{"filedatas":[{"filename":"a.jpg","imagefileid":41,"filesize":"2K","loadlink":"/test?secret=test"},{"filename":"b.jpg","imagefileid":42}]}}
        }
    })")
                    .object();
    auto r = fields.parse(form);
    check(r.id == "MGSJQ-202612-0001" && r.requestId == "710" && r.customer == "示例工厂" &&
              r.demand.value("需升级设备的评审单") == "8P-001" &&
              r.demand.value("升级类型") == "非纯软件升级" && r.demand.value("升级方式") == "现场升级" &&
              r.demand.value("是否需要建单") == "是" && r.demand.value("升级前状态") == "原状" &&
              r.opinions.value("结构负责人意见") == "检查",
          "upgrade mapping and primary key");
    auto regular = fields.parse(QJsonDocument::fromJson(R"({"maindata":{"field8752":{"value":"8A-123"},
        "field8754":{"specialobj":[{"id":"101","name":"业务甲"}],"value":"101"}},"tableInfo":{"main":{"fieldinfomap":{"8752":{"fieldlabel":"评审号"}}}}})")
                                    .object());
    check(!regular.assignedTo("") && !regular.assignedTo("业务甲"), "applicant is not a responsible engineer");
    check(regular.demand["申请人"] == "业务甲", "applicant name from field8754 specialobj");
    auto stored = fields.parse(r.json());
    check(stored.attachments.size() == 2 && !QJsonDocument(stored.json()).toJson().contains("secret") &&
              Attachment::downloadLink(form, stored.attachments.first()) == "/test?secret=test",
          "attachment references without signed URLs");
    check(Endpoints::requestId("https://oa.example.test/index.html?x=1#/main/req?requestid=710&ismonitor=1") ==
                  "710" &&
              !Endpoints::validPath("//other.host") && !Endpoints::validPath("/../login"),
          "workflow URL and route restrictions");
    auto data = bytes("tests/guides.xlsx");
    QTemporaryDir workspace;
    Store db(fields);
    db.unlock(workspace.path(), "1234");
    Engineers roster;
    roster.entries["101"] = QJsonObject{{"name", "同名"}, {"owner", "同名 (101)"}, {"role", "电气"}};
    roster.entries["102"] = QJsonObject{{"name", "同名"}, {"owner", "同名 (102)"}, {"role", "结构"}};
    Store reader(fields);
    rejects([&] { reader.saveEngineers(workspace.path(), {}, roster); },
            "members cannot update the shared roster");
    db.saveEngineers(workspace.path(), {}, roster);
    auto rosterCopy = reader.scan(workspace.path()).engineers;
    check(rosterCopy.names("结构") == QStringList{"同名 (102)"} &&
              rosterCopy.owner("同名", "101") == "同名 (101)" && rosterCopy.owner("同名", "103").isEmpty(),
          "shared engineering specialties and distinct duplicate names");
    rejects([&] { db.saveEngineers(workspace.path(), {}, roster); }, "stale staff update rejected");
    auto orders = db.importWorkbook(data, Sheet::Orders, workspace.path(), "测试");
    auto first = db.scan(workspace.path()).items.first();
    check(orders.saved == 1 && orders.skipped == 1 && first.id == "MG-001" && first.customer == "测试" &&
              first.due == "2024-01-01",
          "hardware sheet by title, normalized headers and serial date");
    check(first.businessManager() == "经理丙" && !first.assignedTo("经理丙"),
          "duplicate order fills manager without adding an engineer");
    check(first.eDone && first.mDone && first.state() == "已完成",
          "non-guide order status completes even without owners");
    first.electric = "A";
    first.due = "2026-07-01";
    db.save(workspace.path(), first, WriteMode::EditGuide, "测试");
    auto second = db.importWorkbook(data, Sheet::Orders, workspace.path(), "测试");
    auto saved = db.scan(workspace.path(), true).items.first();
    check(second.saved == 0 && second.skipped == 2 && saved.electric == "A" && saved.due == "2026-07-01",
          "repeat sync leaves assignments and deadlines intact");
    Record guide;
    guide.id = saved.id;
    guide.order["订单状态"] = "指南";
    guide.order["业务经理"] = "经理丁";
    auto changed = db.save(workspace.path(), guide, WriteMode::SyncSheet, "测试");
    check(!changed.eDone && !changed.mDone && changed.state() == "待指派" && changed.electric == "A",
          "guide stage resets progress without erasing owners");
    check(changed.businessManager() == "经理丁" && changed.electric == "A",
          "new manager replaces previous manager independently of assignments");
    changed.mechanical = "B";
    db.save(workspace.path(), changed, WriteMode::EditGuide, "测试");
    check(db.save(workspace.path(), guide, WriteMode::SyncSheet, "测试").state() == "编写中",
          "repeat guide status preserves assignments");
    rejects([&] { db.importFile("examples/loadForm.json", workspace.path(), "测试", Sheet::Production); },
            "local production import rejects non-XLSX files");
    auto issues = db.importFile("tests/guides.xlsx", workspace.path(), "测试", Sheet::Production);
    auto production = Workbook::read(data, Sheet::Production).rows.first().record;
    check(issues.saved == 2 && reviewType(production.id) == ReviewType::Production &&
              production.electric == "A" && production.mechanical == "B、C" && production.mine("B") &&
              production.mine("C") && GuideNotice::pending(production).size() == 3 &&
              production.due == "2027-03-04" && production.demand["结构责任人"] == "B/C",
          "production rows with same review, multiple owners kept in detail");
    rejects([&] { Workbook::read(data.left(200), Sheet::Orders); }, "truncated workbook rejected");
}
void accessTests(const Fields &fields) {
    QTemporaryDir tmp;
    auto dir = tmp.path();
    Store admin(fields), guest(fields);
    auto data = bytes("tests/guides.xlsx");
    rejects([&] { guest.importWorkbook(data, Sheet::Orders, dir, "guest"); }, "no workbook changes as member");
    rejects([&] { guest.saveTask(dir, {}); }, "member cannot change tasks");
    rejects([&] { guest.unlock(dir, "wrong"); }, "incorrect admin password");
    admin.unlock(dir, "1234");
    Record old;
    old.id = "MG-001";
    old.note = "original";
    old.kind = "性能";
    admin.save(dir, old, WriteMode::New, "A");
    const auto file = dir + "/" + Store::filename(old.id);
    auto legacy = QJsonDocument::fromJson(bytes(file)).object();
    legacy["schema"] = 1;
    QFile fixture(file);
    if (!fixture.open(QIODevice::WriteOnly))
        throw QString("legacy fixture");
    fixture.write(QJsonDocument(legacy).toJson());
    fixture.close();
    auto updates = admin.importWorkbook(data, Sheet::Orders, dir, "A");
    check(QJsonDocument::fromJson(bytes(file)).object().value("schema") == 3,
          "upgrade legacy workspace files on sync");
    auto record = admin.scan(dir, true).items.first();
    check(updates.saved == 0 && updates.updated == 1 && record.requirement() == "性能" &&
              record.due == "2024-01-01" && record.field("订单金额") == "761254" &&
              record.field("订单数量") == "12" && record.field("订单状态") == "备料",
          "existing record enriched from normalized order columns");
    check(!bytes(dir + "/" + Store::filename(old.id)).contains("761254"),
          "shared files contain no plain order amount");
    auto publicRow = guest.scan(dir).items.first();
    check(publicRow.businessManager() == "经理丙", "manager available on existing records to members");
    check(!publicRow.order.contains("订单金额") && publicRow.order.contains("订单数量"),
          "guest data excludes amount");
    rejects([&] { guest.save(dir, record, WriteMode::EditGuide, "guest"); }, "guest cannot change owners");
    rejects([&] { guest.exportFile(dir, dir + "/plain.json", {record}, false); },
            "guest cannot export privileged data");
    publicRow.electric = "not permitted";
    guest.saveNote(dir, publicRow, "team note", "guest");
    rejects([&] { guest.saveNote(dir, publicRow, "overwritten", "guest"); }, "stale team note rejected");
    auto changed = admin.scan(dir, true).items.first();
    check(changed.electric.isEmpty() && changed.note == "team note" && changed.field("订单金额") == "761254",
          "note-only write preserves assignment and encrypted amount");
    guest.unlock(dir, "1234");
    admin.changePassword(dir, "1234", "test-pass");
    check(!guest.isAdmin(dir) && guest.scan(dir).items.first().field("订单金额").isEmpty(),
          "password rotation revokes previous workspace sessions");
    rejects([&] { guest.unlock(dir, "1234"); }, "old password rejected");
    guest.unlock(dir, "test-pass");
    check(guest.scan(dir).items.first().field("订单金额") == "761254",
          "changed password keeps protected amounts readable");
    auto next = guest.scan(dir).items.first();
    next.order["订单状态"] = "已交付";
    next.order["指南最晚下发日期"] = "2027-05-01";
    next.due = "2027-05-01";
    auto synced = guest.save(dir, next, WriteMode::SyncSheet, "A");
    check(synced.due == "2027-05-01" && synced.field("订单状态") == "已交付",
          "automatic deadline follows sheet updates");
    guest.lock();
    check(guest.scan(dir).items.first().field("订单金额").isEmpty(), "logout invalidates decrypted cache");
    Record a, b, c;
    a.id = "8A01-A";
    b.id = "8p01-B";
    c.id = "MGSJQ-003";
    check(a.requirement() == "绕线" && b.requirement() == "性能" && c.requirement() == "绕线",
          "default requirement types");
}
void probe(const Fields &fields, QJsonObject form, QString key) {
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0))
        throw QString("loopback unavailable");
    int loginCount = 0, keyCount = 0, listCount = 0, forms = 0, captchaCount = 0;
    bool validCookies = true, validForms = true, validLogin = true;
    QString address = "http://127.0.0.1:" + QString::number(server.serverPort());
    serveMock(server, [&](const QByteArray &path, const QByteArray &head, const QByteArray &body,
                          QByteArray &response, QByteArray &cookie, int &http) {
        if (path.endsWith("getLoginForm")) {
            ++loginCount;
            response = R"({"loginSetting":{"openRSA":1,"hasValidateCode":"1","validateCodeKey":"K"}})";
            cookie = "Set-Cookie: PRE=ready; Path=/\r\n";
        } else if (path.endsWith("MakeValidateCode")) {
            validCookies &= head.contains("PRE=ready");
            response = "test-picture";
        } else if (path.endsWith("GetRsaInfo")) {
            response = QJsonDocument(QJsonObject{{"rsa_pub", key}, {"rsa_code", "test"}, {"rsa_flag", "FLAG"}})
                           .toJson();
        } else if (path.endsWith("checkLogin")) {
            validLogin &= body.contains("validatecode=79") && body.count("FLAG") == 2 &&
                          !body.contains("dummy-pass") && head.contains("PRE=ready");
            response = R"({"loginstatus":"true"})";
            cookie = "Set-Cookie: OA=verified; Path=/; HttpOnly\r\n";
        } else {
            validCookies &= head.contains("OA=verified");
            if (path.endsWith("FileDownload") && head.contains("fileid=mock"))
                response = "mock-data";
            else if (path.endsWith("getSessionkey")) {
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
    const auto page = client.reviewPage("812345");
    bool includesSession = false;
    for (const auto &cookie : page.cookies)
        includesSession |= cookie.name() == "OA" && cookie.value() == "verified" && cookie.isHttpOnly();
    check(includesSession && page.url.toString() == address +
              "/spa/workflow/static4form/index.html#/main/workflow/req?requestid=812345&ismonitor=1" &&
              Endpoints::requestId(page.url.toString()) == "812345",
          "review page carries authenticated HttpOnly session separately from URL");
    check(page.allows(QUrl(address + "/api/data")) && !page.allows(QUrl("https://foreign.example.test/")) &&
              !page.allows(QUrl("http://127.0.0.1:1")) && !page.allows(QUrl("file:///tmp/a")) &&
              !page.allows(QUrl("https" + address.mid(4))) && client.reviewPage("1&token=test").url.isEmpty(),
          "review browser restricts origin, scheme, port and request id");
    bool blocked = false;
    client.attachment("https://foreign.example.test/weaver/weaver.file.FileDownload?fileid=1",
                      [&](QByteArray, QString e) { blocked = !e.isEmpty(); });
    check(blocked && !client.busy(), "reject cross-origin attachment");
    client.attachment("/weaver/weaver.file.FileDownload?fileid=mock", [&](QByteArray data, QString e) {
        error = e;
        found = data;
        loop.quit();
    });
    wait();
    check(error.isEmpty() && found == "mock-data", "download file via current session");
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
    check(client.reviewPage("812345").cookies.isEmpty(), "expired sessions cannot open a review page");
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
        timingAndAnalysis(fields);
        sharedGuideChanges(fields);
        localWorkbooks(fields);
        workbookFormats(fields);
        productionReviews(fields);
        initialReviews(fields);
        professionalChanges(fields);
        commentsAndMail(fields);
        upgrades(fields);
        accessTests(fields);
        auto key = QString::fromLatin1(bytes("tests/public.b64").trimmed());
        QJsonObject pub{{"rsa_pub", key}, {"rsa_code", "salt"}, {"rsa_flag", "END"}};
        auto token = Security::encrypt("demo", pub);
        check(token.endsWith("END") && QByteArray::fromBase64(token.chopped(3).toLatin1()).size() == 256 &&
                  token != Security::encrypt("demo", pub),
              "RSA randomized padding and suffix");
        rejects([&] { Security::encrypt(QString(512, 'a'), pub); }, "oversize credentials rejected");
        check(OaClient::originFor("https://example.test/") == "https://example.test" &&
                  OaClient::originFor("https://example.test:8190/wui/index.html") ==
                      "https://example.test:8190" &&
                  OaClient::originFor("https://example.test/wui/index.html?x=1").isEmpty() &&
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
