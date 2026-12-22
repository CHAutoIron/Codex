#include "dialogs.h"
#include "access.h"
#include "endpoints.h"
#include "oa.h"
#include "security.h"
namespace {
struct Form : QDialog {
    QVBoxLayout *outer = new QVBoxLayout(this);
    QFormLayout *fields = new QFormLayout;
    QPushButton *ok;
    Form(QWidget *w, QString title, QString action, int width = 450) : QDialog(w) {
        setWindowTitle(title);
        setMinimumWidth(width);
        outer->setContentsMargins(24, 20, 24, 21);
        outer->setSpacing(15);
        outer->addWidget(label(title, "heading"));
        outer->addLayout(fields);
        fields->setHorizontalSpacing(17);
        fields->setVerticalSpacing(12);
        fields->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        auto actions = new QHBoxLayout;
        actions->addStretch();
        auto back = button("取消");
        ok = button(action, "", "primary");
        ok->setDefault(true);
        actions->addWidget(back);
        actions->addWidget(ok);
        outer->addLayout(actions);
        connect(back, &QPushButton::clicked, this, &QDialog::reject);
    }
    void hint(QString s, bool warning = false) {
        auto l = label(s, warning ? "warning" : "muted");
        l->setWordWrap(true);
        fields->addRow(l);
    }
};
QDateEdit *deadlineField(Form &d, const QString &due = {}) {
    auto dated = new QCheckBox("截止日期");
    dated->setChecked(!due.isEmpty());
    auto date =
        new QDateEdit(due.isEmpty() ? QDate::currentDate().addDays(7) : QDate::fromString(due, Qt::ISODate));
    date->setCalendarPopup(true);
    date->setDisplayFormat("yyyy-MM-dd");
    date->setEnabled(dated->isChecked());
    QObject::connect(dated, &QCheckBox::toggled, date, &QDateEdit::setEnabled);
    d.fields->addRow(dated, date);
    return date;
}
struct ScheduleInput {
    QCheckBox *enabled = new QCheckBox("开始时间");
    QDateTimeEdit *start = new QDateTimeEdit;
    QDoubleSpinBox *electrical = new QDoubleSpinBox, *structural = new QDoubleSpinBox,
                   *guide = new QDoubleSpinBox;
    ScheduleInput(Form &form, const WorkPlan &plan) {
        start->setObjectName("planStart");
        start->setDisplayFormat("yyyy-MM-dd HH:mm");
        start->setCalendarPopup(true);
        start->setDateTime(plan.start.isEmpty() ? QDateTime::currentDateTime()
                                                : QDateTime::fromString(plan.start, Qt::ISODate).toLocalTime());
        enabled->setChecked(!plan.start.isEmpty());
        start->setEnabled(enabled->isChecked());
        QObject::connect(enabled, &QCheckBox::toggled, start, &QWidget::setEnabled);
        form.fields->addRow(enabled, start);
        auto hours = new QHBoxLayout;
        hours->setSpacing(8);
        auto add = [&](QDoubleSpinBox *box, QString role, double value) {
            box->setObjectName(role + "用时");
            box->setAccessibleName(role + "预计用时（小时）");
            box->setDecimals(2);
            box->setRange(0, 9999);
            box->setSingleStep(0.5);
            box->setSpecialValueText("未填");
            box->setValue(value);
            hours->addWidget(label(role));
            hours->addWidget(box, 1);
        };
        add(structural, "结构", plan.mechanicalHours);
        add(electrical, "电气", plan.electricHours);
        form.fields->addRow("专业预计（小时）", hours);
        guide->setObjectName("指南预计用时");
        guide->setDecimals(2);
        guide->setRange(0, 9999);
        guide->setSingleStep(0.5);
        guide->setValue(plan.guideHours);
        guide->setSuffix(" 小时");
        guide->setToolTip("设为 0 使用结构与电气预计用时之和");
        auto total = [g = guide, e = electrical, m = structural] {
            g->setSpecialValueText(QString("自动合计 %1 小时").arg(e->value() + m->value(), 0, 'f', 2));
        };
        for (auto box : {electrical, structural})
            QObject::connect(box, qOverload<double>(&QDoubleSpinBox::valueChanged), guide, total);
        total();
        form.fields->addRow("指南预计用时", guide);
    }
    WorkPlan value() const {
        return {enabled->isChecked() ? start->dateTime().toUTC().toString(Qt::ISODateWithMs) : QString(),
                electrical->value(), structural->value(), guide->value()};
    }
};

QString deadline(QDateEdit *date) {
    return date->isEnabled() ? date->date().toString(Qt::ISODate) : QString();
}
} // namespace
namespace Dialogs {
void info(QWidget *w, QString title, QString message, QStringList details) {
    QMessageBox box(w);
    box.setWindowTitle(title);
    box.setTextFormat(Qt::PlainText);
    box.setText(message);
    if (!details.isEmpty())
        box.setDetailedText(details.mid(0, 200).join("\n"));
    box.addButton("知道了", QMessageBox::AcceptRole);
    box.exec();
}
bool reopen(QWidget *w, Record &record) {
    Form d(w, "重新指定截止日期", "转入指南编写");
    d.fields->addRow("评审单号", label(record.id, "id"));
    d.fields->addRow("原截止日期", label(record.due.isEmpty() ? "未设置" : record.due));
    auto date = new QDateEdit(QDate::currentDate().addDays(7));
    date->setMinimumDate(QDate::currentDate());
    date->setDisplayFormat("yyyy-MM-dd");
    date->setCalendarPopup(true);
    d.fields->addRow("新截止日期", date);
    d.hint("保留现有负责人和备注，重置本轮工时和完成状态。新期限不会被建单表自动覆盖。");
    QObject::connect(d.ok, &QPushButton::clicked, &d, &QDialog::accept);
    if (d.exec() != QDialog::Accepted)
        return false;
    record.due = date->date().toString(Qt::ISODate);
    return true;
}
bool login(QWidget *w, LoginInfo &data) {
    Form d(w, "登录泛微 OA", "继续登录", 465);
    QSettings cfg;
    auto site = new QLineEdit(Endpoints::site());
    site->setPlaceholderText("https://oa.example.com:8190");
    auto user = new QLineEdit(cfg.value("oa/user").toString());
    user->setPlaceholderText("OA 账号");
    auto pass = new QLineEdit;
    pass->setEchoMode(QLineEdit::Password);
    auto remember = new QCheckBox("在这台电脑记住账号及密码");
#ifndef Q_OS_WIN
    remember->setEnabled(false);
#endif
    auto automatic = new QCheckBox("使用 OA 功能时自动登录");
    auto updateAutomatic = [&] {
        const bool enabled = remember->isChecked() && !OaClient::originFor(site->text()).isEmpty();
        automatic->setEnabled(enabled);
        if (!enabled)
            automatic->setChecked(false);
    };
    QObject::connect(remember, &QCheckBox::toggled, &d, updateAutomatic);
    auto forget = button("移除已保存的密码", "", "flat");
    d.hint("可粘贴 OA 首页地址（含 /wui/index.html）。若启用验证码，下一步会显示图片。");
    d.fields->addRow("OA 网址", site);
    d.fields->addRow("账号", user);
    d.fields->addRow("密码", pass);
    d.fields->addRow("", remember);
    d.fields->addRow("", automatic);
    d.fields->addRow("", forget);
    QString savedSite = OaClient::originFor(site->text()), savedUser = user->text();
    bool hasSaved = !savedUser.isEmpty() && !Security::read(savedSite, savedUser).isEmpty();
    auto sync = [&] {
        bool matched =
            hasSaved && savedSite == OaClient::originFor(site->text()) && savedUser == user->text().trimmed();
        pass->clear();
        pass->setPlaceholderText(matched ? "已安全保存，留空即可使用" : "输入密码");
        remember->setChecked(matched);
        updateAutomatic();
        automatic->setChecked(automatic->isEnabled() && matched && cfg.value("oa/automatic").toBool());
        forget->setVisible(matched);
    };
    sync();
    QObject::connect(site, &QLineEdit::textEdited, &d, sync);
    QObject::connect(user, &QLineEdit::textEdited, &d, sync);
    QObject::connect(forget, &QPushButton::clicked, &d, [&] {
        if (!Security::forget(savedSite, savedUser)) {
            info(&d, "移除失败", "请在 Windows 凭据管理器内检查。");
            return;
        }
        hasSaved = false;
        cfg.remove("oa/user");
        cfg.remove("oa/automatic");
        sync();
    });
    QObject::connect(d.ok, &QPushButton::clicked, &d, [&] {
        auto origin = OaClient::originFor(site->text());
        auto name = user->text().trimmed();
        auto pwd = pass->text();
        if (pwd.isEmpty() && forget->isVisible())
            pwd = Security::read(origin, name);
        if (origin.isEmpty() || name.isEmpty() || pwd.isEmpty()) {
            info(&d, "数据不完整", "请填入根地址、账号及密码。仅支持根地址或 /wui/index.html，不含参数。");
            return;
        }
        data = {origin, name, pwd, remember->isChecked(), automatic->isChecked()};
        d.accept();
    });
    if (site->text().isEmpty())
        site->setFocus();
    else if (user->text().isEmpty())
        user->setFocus();
    else
        pass->setFocus();
    return d.exec() == QDialog::Accepted;
}
QString captcha(QWidget *w, QByteArray img) {
    QBuffer buf(&img);
    buf.open(QIODevice::ReadOnly);
    QImageReader reader(&buf);
    auto size = reader.size();
    if (!size.isValid() || size.width() > 2048 || size.height() > 1024)
        throw QString("未收到有效验证码图片，请检查 OA 网址。");
    QPixmap pic = QPixmap::fromImage(reader.read());
    if (pic.isNull())
        throw QString("无法解码验证码。");
    Form d(w, "输入 OA 验证码", "登录", 360);
    auto row = new QHBoxLayout;
    auto image = new QLabel;
    image->setPixmap(pic.scaled(180, 65, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    auto refresh = button("换一张", "refresh", "flat");
    row->addWidget(image);
    row->addWidget(refresh);
    d.fields->addRow(row);
    auto input = new QLineEdit;
    input->setPlaceholderText("输入图中的字符");
    d.fields->addRow(input);
    QObject::connect(refresh, &QPushButton::clicked, &d, [&] { d.done(2); });
    QObject::connect(d.ok, &QPushButton::clicked, &d, [&] {
        if (!input->text().trimmed().isEmpty())
            d.accept();
    });
    input->setFocus();
    int r = d.exec();
    return r == 2 ? "\n" : r == 1 ? input->text().trimmed() : QString();
}
QStringList numbers(QWidget *w) {
    Form d(w, "从 OA 导入评审", "开始查询", 500);
    d.hint("8A、8P、PD、MG- 属于指南编写，MGSJ 属于指南升级。也可输入流程 ID 或 OA 表单链接。可从 Excel "
           "粘贴一整列，以换行、逗号或空格分隔。重复单号会自动合并。");
    auto t = new QPlainTextEdit;
    t->setPlaceholderText("8A-20250304-001\n8P-20250304-002\nMG-20250304-007");
    d.fields->addRow(t);
    auto file = button("加载 TXT 列表", "folder");
    d.fields->addRow(file);
    d.hint("已存在的单号会更新评审数据，保留原有指南分工。");
    QObject::connect(file, &QPushButton::clicked, &d, [&] {
        QString p = QFileDialog::getOpenFileName(&d, "加载单号列表", {}, "TXT (*.txt)");
        if (p.isEmpty())
            return;
        QFile f(p);
        if (!f.open(QIODevice::ReadOnly) || f.size() > 1024 * 1024) {
            info(&d, "无法加载", "请使用 1 MB 以内的 UTF-8 纯文本文件。");
            return;
        }
        t->appendPlainText(QString::fromUtf8(f.readAll()));
    });
    QStringList result;
    QObject::connect(d.ok, &QPushButton::clicked, &d, [&] {
        result = t->toPlainText().split(QRegularExpression("[\\s,，;；]+"), Qt::SkipEmptyParts);
        for (auto &s : result) {
            if (s.contains("://")) {
                s = Endpoints::requestId(s);
                if (!numericId(s)) {
                    info(&d, "格式不符", "链接中缺少数字 requestid。");
                    return;
                }
            } else
                s = normalizeId(s);
        }
        result.removeDuplicates();
        if (result.isEmpty() || result.size() > 2000) {
            info(&d, "单号列表", "每批请输入 1 至 2000 条。");
            return;
        }
        for (auto &s : result) {
            Record r;
            r.id = s;
            if (!r.validate().isEmpty()) {
                info(&d, "格式不符", "请核对单号 " + s.left(100));
                return;
            }
        }
        d.accept();
    });
    return d.exec() == 1 ? result : QStringList{};
}
bool edit(QWidget *w, Record &r, const Engineers &engineers, bool fresh) {
    Form d(w, fresh ? "手动添加评审" : "编辑指南分工", "保存", 535);
    d.fields->setVerticalSpacing(8);
    d.outer->setSpacing(10);
    auto id = new QLineEdit(r.reviewNumber());
    id->setPlaceholderText(fresh ? "输入评审单号" : "未提供评审单号");
    id->setReadOnly(!fresh);
    auto customer = new QLineEdit(r.customer);
    customer->setReadOnly(!fresh);
    d.fields->addRow("评审单号", id);
    if (r.category() == ReviewType::Production)
        d.fields->addRow("生产订单号 / 序列号", label(r.field("生产订单号") + " / " + r.field("序列号")));
    d.fields->addRow("客户名称", customer);
    d.hint("可按专业选择负责人，未指派也能完成。勾选时记录时间，保存后生效。");
    auto make = [&](QString title, QString person, bool done, QString finished) {
        auto row = new QHBoxLayout;
        auto box = new QComboBox;
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->addItem("未指派", QString(""));
        for (const auto &name : engineers.names(title.left(2)))
            box->addItem(name, name);
        box->setPlaceholderText(person + "（保留原分工）");
        box->setCurrentIndex(person.isEmpty() ? 0 : box->findData(person));
        auto c = new QCheckBox("已完成");
        c->setObjectName(title.left(2) + "完成");
        c->setChecked(done);
        c->setProperty("finishedAt", finished);
        c->setToolTip("勾选时记录本专业完成时间，保存后生效");
        QObject::connect(c, &QCheckBox::clicked, &d,
                         [c](bool checked) { c->setProperty("finishedAt", checked ? clockNow() : QString()); });
        QObject::connect(box, qOverload<int>(&QComboBox::currentIndexChanged), &d, [=](int) {
            const bool retained = done && box->currentData().toString() == person;
            c->setChecked(retained);
            c->setProperty("finishedAt", retained ? finished : QString());
        });
        row->addWidget(box, 1);
        row->addWidget(c);
        d.fields->addRow(title, row);
        return qMakePair(box, c);
    };
    auto e = make("电气负责人", r.electric, r.eDone, r.electricFinished);
    auto m = make("结构负责人", r.mechanical, r.mDone, r.mechanicalFinished);
    auto kind = new QComboBox;
    kind->setObjectName("requirementType");
    kind->addItems({"自动", "绕线", "性能"});
    auto automatic = [=] {
        auto data = r;
        data.kind.clear();
        if (fresh)
            data.id = id->text();
        auto current = data.requirement();
        kind->setItemText(0, current.isEmpty() ? QString("自动") : QString("自动 · ") + current);
    };
    automatic();
    QObject::connect(id, &QLineEdit::textChanged, &d, automatic);
    if (!r.kind.isEmpty())
        kind->setCurrentText(r.kind);
    auto options = new QHBoxLayout;
    auto complete = button("完成整份指南", "", "accent");
    options->addWidget(kind, 1);
    options->addWidget(complete);
    QObject::connect(complete, &QPushButton::clicked, &d, [=] {
        auto stamp = clockNow();
        for (auto box : {e.second, m.second}) {
            if (box->isChecked())
                continue;
            box->setChecked(true);
            box->setProperty("finishedAt", stamp);
        }
    });
    d.fields->addRow("需求类型", options);
    auto date = deadlineField(d, r.due);
    ScheduleInput schedule(d, r.plan);
    auto enableStart = [=](int index) {
        if (index > 0 && r.plan.start.isEmpty() && !r.eDone && !r.mDone)
            schedule.enabled->setChecked(true);
    };
    for (auto box : {e.first, m.first})
        QObject::connect(box, qOverload<int>(&QComboBox::currentIndexChanged), &d, enableStart);
    auto notes = new QPlainTextEdit(r.note);
    notes->setMaximumHeight(58);
    notes->setPlaceholderText("交接事项、进度或内部说明");
    d.fields->addRow("备注", notes);
    QObject::connect(d.ok, &QPushButton::clicked, &d, [&] {
        if (fresh)
            r.id = normalizeId(id->text());
        r.kind = kind->currentIndex() == 0 ? QString() : kind->currentText();
        r.customer = customer->text().trimmed();
        if (e.first->currentIndex() >= 0)
            r.electric = e.first->currentData().toString();
        if (m.first->currentIndex() >= 0)
            r.mechanical = m.first->currentData().toString();
        r.eDone = e.second->isChecked();
        r.mDone = m.second->isChecked();
        r.plan = schedule.value();
        r.electricFinished = e.second->property("finishedAt").toString();
        r.mechanicalFinished = m.second->property("finishedAt").toString();
        r.note = notes->toPlainText().trimmed();
        r.due = deadline(date);
        if (auto err = r.validate(); !err.isEmpty()) {
            info(&d, "无法保存", err);
            return;
        }
        d.accept();
    });
    if (!fresh)
        e.first->setFocus();
    return d.exec() == 1;
}
bool assign(QWidget *w, int count, const Engineers &engineers, QString &electric, QString &mechanical,
            QString &due, WorkPlan &plan) {
    Form d(w, QString("批量指派 %1 条评审").arg(count), "补上空缺", 460);
    d.hint("只补充空缺的负责人、日期和预计用时。已有安排和已完成的评审保持不变。");
    auto field = [&](QString title) {
        auto c = new QComboBox;
        c->addItem("本次不变更", QString(""));
        for (const auto &name : engineers.names(title.left(2)))
            c->addItem(name, name);
        d.fields->addRow(title, c);
        return c;
    };
    auto a = field("电气负责人"), b = field("结构负责人");
    auto date = deadlineField(d);
    ScheduleInput schedule(d, {});
    for (auto box : {a, b})
        QObject::connect(box, qOverload<int>(&QComboBox::currentIndexChanged), &d, [=](int index) {
            if (index > 0)
                schedule.enabled->setChecked(true);
        });
    QObject::connect(d.ok, &QPushButton::clicked, &d, [&] {
        electric = a->currentData().toString();
        mechanical = b->currentData().toString();
        due = deadline(date);
        plan = schedule.value();
        if ((electric.isEmpty() && mechanical.isEmpty() && due.isEmpty() && plan.start.isEmpty() &&
             !plan.electricHours && !plan.mechanicalHours && !plan.guideHours) ||
            !personError(electric).isEmpty() || !personError(mechanical).isEmpty()) {
            info(&d, "检查人选", "请选择负责人或填写时间安排，每个专业限一位负责人。");
            return;
        }
        d.accept();
    });
    return d.exec() == 1;
}
bool preferences(QWidget *w, QString &dir, const QString &user, const QString &local) {
    Form d(w, "工作区设置", "应用", 540);
    auto name = new QLineEdit(user);
    name->setReadOnly(true);
    name->setPlaceholderText("登录 OA 后自动获取");
    d.fields->addRow("我的姓名", name);
    d.hint("姓名由 OA 个人信息提供，用于我的待办、变更历程和桌面提醒。");
    auto path = new QLineEdit(QDir::toNativeSeparators(dir));
    auto browse = button("选择", "folder");
    auto row = new QHBoxLayout;
    row->addWidget(path, 1);
    row->addWidget(browse);
    d.fields->addRow("工作目录", row);
    auto locations = new QHBoxLayout;
    auto preset = button("默认共享目录", "folder", "accent");
    preset->setToolTip(QDir::toNativeSeparators(Endpoints::defaultWorkspace()));
    locations->addWidget(preset);
    QObject::connect(preset, &QPushButton::clicked, &d, [path] {
        path->setText(QDir::toNativeSeparators(Endpoints::defaultWorkspace()));
        path->setFocus();
        path->end(false);
    });
    auto lan = button("选择局域网共享目录", "folder");
    auto reset = button("使用本机工作区", "", "flat");
    locations->addWidget(lan);
    locations->addWidget(reset);
    d.fields->addRow("", locations);
    QObject::connect(lan, &QPushButton::clicked, &d, [&] {
        const QString host = "//192.168.2.36/";
        path->setText(QDir::toNativeSeparators(host));
#ifdef Q_OS_WIN
        auto selected = QFileDialog::getExistingDirectory(&d, "选择组内共享文件夹", host);
        if (!selected.isEmpty())
            path->setText(QDir::toNativeSeparators(selected));
#endif
        path->setFocus();
        path->end(false);
    });
    QObject::connect(browse, &QPushButton::clicked, &d, [&] {
        auto p = QFileDialog::getExistingDirectory(&d, "选择专用文件夹", local);
        if (!p.isEmpty())
            path->setText(QDir::toNativeSeparators(p));
    });
    QObject::connect(reset, &QPushButton::clicked, &d, [&] { path->setText(QDir::toNativeSeparators(local)); });
    d.hint("默认使用 192.168.2.36 上的绕线组工作目录。也可选择或粘贴完整共享路径。每 12 "
           "秒同步进度与个人任务。切换目录需要管理员验证，原有记录保留在原处。",
           true);
    QObject::connect(d.ok, &QPushButton::clicked, &d, [&] {
        auto p = QDir::fromNativeSeparators(path->text().trimmed());
        if (p.startsWith("//") && p.mid(2).split('/', Qt::SkipEmptyParts).size() < 2) {
            info(&d, "目录不完整", "请在服务器下选择具体的共享文件夹。");
            return;
        }
        if (p.isEmpty() || !QDir::isAbsolutePath(p)) {
            info(&d, "数据不完整", "请填写工作区绝对路径。");
            return;
        }
        dir = QDir::cleanPath(p);
        d.accept();
    });
    return d.exec() == 1;
}
bool columns(QWidget *w, QStringList &columns, const QList<Record> &items, const QStringList &defaults,
             bool admin, bool production) {
    Form d(w, "自定义列表字段", "应用", 415);
    d.hint("勾选要显示的字段。可拖动表头改变顺序或拉动边界调整宽度。");
    auto list = new QListWidget;
    list->setMinimumHeight(315);
    d.fields->addRow(list);
    auto standard = Record::columns();
    QStringList all =
        production ? defaults + Record::productionFields() + standard + columns : standard + defaults + columns;
    QSet<QString> more;
    for (auto &r : items)
        for (auto k : r.demand.keys() + r.order.keys())
            more.insert(k);
    auto keys = more.values();
    keys.sort();
    all += keys;
    all.removeDuplicates();
    for (auto &s : all) {
        if (!admin && Access::financial(s))
            continue;
        auto it = new QListWidgetItem(s, list);
        it->setCheckState(columns.contains(s) ? Qt::Checked : Qt::Unchecked);
        if (s == standard.first())
            it->setFlags(Qt::ItemIsUserCheckable);
    }
    auto reset = button("恢复默认字段");
    d.fields->addRow(reset);
    QObject::connect(reset, &QPushButton::clicked, &d, [&] {
        for (int i = 0; i < list->count(); ++i)
            list->item(i)->setCheckState(defaults.contains(list->item(i)->text()) ? Qt::Checked
                                                                                  : Qt::Unchecked);
    });
    QObject::connect(d.ok, &QPushButton::clicked, &d, [&] {
        columns.clear();
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->checkState() == Qt::Checked)
                columns << list->item(i)->text();
        d.accept();
    });
    return d.exec() == 1;
}
} // namespace Dialogs
