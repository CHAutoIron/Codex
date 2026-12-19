#include "dialogs.h"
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
bool login(QWidget *w, LoginInfo &data) {
    Form d(w, "登入泛微 OA", "繼續登入", 465);
    QSettings cfg;
    auto site = new QLineEdit(cfg.value("oa/site", qEnvironmentVariable("OA_BASE_URL")).toString());
    site->setPlaceholderText("https://oa.example.com:8190");
    auto user = new QLineEdit(cfg.value("oa/user").toString());
    user->setPlaceholderText("OA 帳號");
    auto pass = new QLineEdit;
    pass->setEchoMode(QLineEdit::Password);
    auto remember = new QCheckBox("在這台電腦記住帳號及密碼");
#ifndef Q_OS_WIN
    remember->setEnabled(false);
#endif
    auto forget = button("移除已儲存的密碼", "", "flat");
    d.hint("請填入登入頁面的根網址，包含通訊協定及埠號。若站台啟用驗證碼，下一步會顯示圖片。");
    d.fields->addRow("OA 網址", site);
    d.fields->addRow("帳號", user);
    d.fields->addRow("密碼", pass);
    d.fields->addRow("", remember);
    d.fields->addRow("", forget);
    QString savedSite = OaClient::originFor(site->text()), savedUser = user->text();
    bool hasSaved = !savedUser.isEmpty() && !Security::read(savedSite, savedUser).isEmpty();
    auto sync = [&] {
        bool matched =
            hasSaved && savedSite == OaClient::originFor(site->text()) && savedUser == user->text().trimmed();
        pass->clear();
        pass->setPlaceholderText(matched ? "已安全儲存，留空即可使用" : "輸入密碼");
        remember->setChecked(matched);
        forget->setVisible(matched);
    };
    sync();
    QObject::connect(site, &QLineEdit::textEdited, &d, sync);
    QObject::connect(user, &QLineEdit::textEdited, &d, sync);
    QObject::connect(forget, &QPushButton::clicked, &d, [&] {
        if (!Security::forget(savedSite, savedUser)) {
            info(&d, "移除失敗", "請在 Windows 認證管理員內檢查。");
            return;
        }
        hasSaved = false;
        cfg.remove("oa/user");
        sync();
    });
    QObject::connect(d.ok, &QPushButton::clicked, &d, [&] {
        auto origin = OaClient::originFor(site->text());
        auto name = user->text().trimmed();
        auto pwd = pass->text();
        if (pwd.isEmpty() && forget->isVisible())
            pwd = Security::read(origin, name);
        if (origin.isEmpty() || name.isEmpty() || pwd.isEmpty()) {
            info(&d, "資料不完整", "請填入根網址、帳號及密碼。網址請勿包含路徑或參數。");
            return;
        }
        if (origin.startsWith("http://")) {
            QMessageBox m(&d);
            m.setWindowTitle("HTTP 連線提示");
            m.setTextFormat(Qt::PlainText);
            m.setText("此站台使用 HTTP，Cookie 和表單資料可被攔截。若 OA 未開啟 "
                      "RSA，密碼也會以明文傳輸。\n\n請優先改用 "
                      "HTTPS。僅在公司核准的內網中，核對以下位址後才繼續。\n" +
                      origin);
            auto no = m.addButton("返回修改", QMessageBox::RejectRole);
            auto yes = m.addButton("確認本次連線", QMessageBox::AcceptRole);
            m.setDefaultButton(no);
            m.exec();
            if (m.clickedButton() != yes)
                return;
        }
        data = {origin, name, pwd, remember->isChecked()};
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
        throw QString("未收到有效驗證碼圖片，請檢查 OA 網址。");
    QPixmap pic = QPixmap::fromImage(reader.read());
    if (pic.isNull())
        throw QString("無法解碼驗證碼。");
    Form d(w, "輸入 OA 驗證碼", "登入", 360);
    auto row = new QHBoxLayout;
    auto image = new QLabel;
    image->setPixmap(pic.scaled(180, 65, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    auto refresh = button("換一張", "refresh", "flat");
    row->addWidget(image);
    row->addWidget(refresh);
    d.fields->addRow(row);
    auto input = new QLineEdit;
    input->setPlaceholderText("輸入圖中的字元");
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
    Form d(w, "從 OA 匯入評審", "開始查詢", 500);
    d.hint("輸入評審單號或純數字流程 ID。可從 Excel 貼上一整欄，以換行、逗號或空格分隔。重複單號會自動合併。");
    auto t = new QPlainTextEdit;
    t->setPlaceholderText("MG-20250304-007\n1017502");
    d.fields->addRow(t);
    auto file = button("載入 TXT 清單", "folder");
    d.fields->addRow(file);
    d.hint("已存在的單號會更新 OA 資料，保留原有指南分工。");
    QObject::connect(file, &QPushButton::clicked, &d, [&] {
        QString p = QFileDialog::getOpenFileName(&d, "載入單號清單", {}, "TXT (*.txt)");
        if (p.isEmpty())
            return;
        QFile f(p);
        if (!f.open(QIODevice::ReadOnly) || f.size() > 1024 * 1024) {
            info(&d, "無法載入", "請使用 1 MB 以內的 UTF-8 純文字檔。");
            return;
        }
        t->appendPlainText(QString::fromUtf8(f.readAll()));
    });
    QStringList result;
    QObject::connect(d.ok, &QPushButton::clicked, &d, [&] {
        result = t->toPlainText().toUpper().split(QRegularExpression("[\\s,，;；]+"), Qt::SkipEmptyParts);
        result.removeDuplicates();
        if (result.isEmpty() || result.size() > 2000) {
            info(&d, "單號清單", "每批請輸入 1 至 2000 筆。");
            return;
        }
        for (auto &s : result) {
            Record r;
            r.id = s;
            if (!r.validate().isEmpty()) {
                info(&d, "格式不符", "請核對單號 " + s.left(100));
                return;
            }
        }
        d.accept();
    });
    return d.exec() == 1 ? result : QStringList{};
}
bool edit(QWidget *w, Record &r, QStringList people, bool fresh) {
    Form d(w, fresh ? "手動新增評審" : "編輯指南分工", "儲存", 475);
    auto id = new QLineEdit(r.id);
    id->setPlaceholderText("輸入評審單號");
    id->setReadOnly(!fresh);
    auto customer = new QLineEdit(r.customer);
    customer->setReadOnly(!fresh);
    d.fields->addRow("評審單號", id);
    d.fields->addRow("客戶名稱", customer);
    d.hint("每個專業可指派一人。更換負責人時，該項將回到待完成狀態。");
    auto make = [&](QString title, QString person, bool done) {
        auto row = new QHBoxLayout;
        auto box = new QComboBox;
        box->setEditable(true);
        box->setInsertPolicy(QComboBox::NoInsert);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->addItem("");
        box->addItems(people);
        box->setEditText(person);
        box->lineEdit()->setPlaceholderText("選擇或輸入姓名");
        auto c = new QCheckBox("已完成");
        c->setChecked(done);
        c->setEnabled(!person.isEmpty());
        QObject::connect(box, &QComboBox::currentTextChanged, &d, [=](QString t) {
            c->setEnabled(!t.trimmed().isEmpty());
            c->setChecked(done && t.trimmed() == person);
        });
        row->addWidget(box, 1);
        row->addWidget(c);
        d.fields->addRow(title, row);
        return qMakePair(box, c);
    };
    auto e = make("電氣負責人", r.electric, r.eDone), m = make("結構負責人", r.mechanical, r.mDone);
    auto dated = new QCheckBox("截止日期");
    dated->setChecked(!r.due.isEmpty());
    auto date = new QDateEdit(r.due.isEmpty() ? QDate::currentDate().addDays(7)
                                              : QDate::fromString(r.due, Qt::ISODate));
    date->setCalendarPopup(true);
    date->setDisplayFormat("yyyy-MM-dd");
    date->setEnabled(dated->isChecked());
    QObject::connect(dated, &QCheckBox::toggled, date, &QDateEdit::setEnabled);
    d.fields->addRow(dated, date);
    auto notes = new QPlainTextEdit(r.note);
    notes->setMaximumHeight(95);
    notes->setPlaceholderText("交接事項、進度或內部說明");
    d.fields->addRow("備註", notes);
    QObject::connect(d.ok, &QPushButton::clicked, &d, [&] {
        r.id = normalizeId(id->text());
        r.customer = customer->text().trimmed();
        r.electric = e.first->currentText().trimmed();
        r.mechanical = m.first->currentText().trimmed();
        r.eDone = e.second->isChecked();
        r.mDone = m.second->isChecked();
        r.note = notes->toPlainText().trimmed();
        r.due = dated->isChecked() ? date->date().toString(Qt::ISODate) : QString();
        if (auto err = r.validate(); !err.isEmpty()) {
            info(&d, "無法儲存", err);
            return;
        }
        d.accept();
    });
    if (!fresh)
        e.first->setFocus();
    return d.exec() == 1;
}
bool assign(QWidget *w, int count, QStringList people, QString &electric, QString &mechanical) {
    Form d(w, QString("批次指派 %1 筆評審").arg(count), "補上空缺", 460);
    d.hint("只會填入尚未指派的欄位，已有人選和已完成的項目均會保留。留空的專業不作更動。");
    auto field = [&](QString title) {
        auto c = new QComboBox;
        c->setEditable(true);
        c->addItem("");
        c->addItems(people);
        c->setInsertPolicy(QComboBox::NoInsert);
        c->lineEdit()->setPlaceholderText("本次不變更");
        d.fields->addRow(title, c);
        return c;
    };
    auto a = field("電氣負責人"), b = field("結構負責人");
    QObject::connect(d.ok, &QPushButton::clicked, &d, [&] {
        electric = a->currentText().trimmed();
        mechanical = b->currentText().trimmed();
        if ((electric.isEmpty() && mechanical.isEmpty()) || !personError(electric).isEmpty() ||
            !personError(mechanical).isEmpty()) {
            info(&d, "檢查人選", "至少填一個專業，每個專業限一位負責人。");
            return;
        }
        d.accept();
    });
    return d.exec() == 1;
}
bool preferences(QWidget *w, QString &dir, QString &user, QStringList &people, const QString &local) {
    Form d(w, "工作區設定", "套用", 540);
    auto name = new QLineEdit(user);
    name->setPlaceholderText("與指派名單一致的姓名或工號");
    d.fields->addRow("我的姓名", name);
    d.hint("此名稱用於「我的待辦」、變更歷程及桌面提醒。建議同名人員加上工號。");
    auto path = new QLineEdit(QDir::toNativeSeparators(dir));
    auto browse = button("選取", "folder");
    auto row = new QHBoxLayout;
    row->addWidget(path, 1);
    row->addWidget(browse);
    d.fields->addRow("工作目錄", row);
    auto reset = button("使用本機工作區", "", "flat");
    d.fields->addRow("", reset);
    QObject::connect(browse, &QPushButton::clicked, &d, [&] {
        auto p = QFileDialog::getExistingDirectory(&d, "選取專用資料夾", local);
        if (!p.isEmpty())
            path->setText(QDir::toNativeSeparators(p));
    });
    QObject::connect(reset, &QPushButton::clicked, &d, [&] { path->setText(QDir::toNativeSeparators(local)); });
    d.hint("多人協作時請選用同一個受限的 Windows SMB "
           "共用目錄。目錄內成員可讀寫全部評審資料。切換不會搬移原有記錄。",
           true);
    auto members = new QPlainTextEdit(people.join("\n"));
    members->setMaximumHeight(110);
    members->setPlaceholderText("每行一位，亦可在分工時直接輸入");
    d.fields->addRow("常用成員", members);
    d.hint("本機名單會與工作區已出現的姓名合併，密碼和 Cookie 不會存放在共用目錄。");
    QObject::connect(d.ok, &QPushButton::clicked, &d, [&] {
        auto s = name->text().trimmed(), p = QDir::fromNativeSeparators(path->text().trimmed());
        if (s.isEmpty() || !personError(s).isEmpty() || p.isEmpty() || !QDir::isAbsolutePath(p)) {
            info(&d, "資料不完整", "請填寫個人名稱和工作區絕對路徑。");
            return;
        }
        QStringList list;
        for (auto part : members->toPlainText().split('\n')) {
            if (part.trimmed().isEmpty())
                continue;
            if (!personError(part).isEmpty()) {
                info(&d, "成員格式", "每行限一位成員。");
                return;
            }
            list << part.trimmed();
        }
        list.removeDuplicates();
        people = list;
        user = s;
        dir = QDir::cleanPath(p);
        d.accept();
    });
    return d.exec() == 1;
}
bool columns(QWidget *w, QStringList &columns, const QList<Record> &items) {
    Form d(w, "自訂清單欄位", "套用", 415);
    d.hint("勾選要顯示的欄位。可拖曳表頭改變順序或拉動邊界調整寬度。");
    auto list = new QListWidget;
    list->setMinimumHeight(315);
    d.fields->addRow(list);
    auto standard = Record::columns();
    QStringList all = standard + columns;
    QSet<QString> more;
    for (auto &r : items)
        for (auto k : r.demand.keys())
            more.insert(k);
    auto keys = more.values();
    keys.sort();
    all += keys;
    all.removeDuplicates();
    for (auto &s : all) {
        auto it = new QListWidgetItem(s, list);
        it->setCheckState(columns.contains(s) ? Qt::Checked : Qt::Unchecked);
        if (s == standard.first())
            it->setFlags(Qt::ItemIsUserCheckable);
    }
    auto reset = button("恢復預設欄位");
    d.fields->addRow(reset);
    QObject::connect(reset, &QPushButton::clicked, &d, [&] {
        for (int i = 0; i < list->count(); ++i)
            list->item(i)->setCheckState(i < 6 ? Qt::Checked : Qt::Unchecked);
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
