#include "window.h"
#include "dialogs.h"
#include "security.h"

namespace {
QFrame *panel() {
    auto p = new QFrame;
    p->setObjectName("panel");
    return p;
}
QFrame *rule() {
    auto r = new QFrame;
    r->setObjectName("rule");
    return r;
}
QStringList idsOf(const QList<Record> &items) {
    QStringList out;
    for (const auto &r : items)
        out << r.id;
    return out;
}
QString detailHtml(const QJsonObject &obj, QString empty) {
    QString out;
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        auto v = joinValue(it.value());
        if (v.isEmpty())
            v = "尚未填寫";
        out += "<p style='font-size:12px;color:#667891;margin:12px 0 3px 0'>" + html(it.key()) +
               "</p><p style='font-size:14px;color:#172d4c;margin:0 0 12px 0'>" + html(v) + "</p>";
    }
    return out.isEmpty() ? "<p style='color:#65768e'>" + empty + "</p>" : out;
}
} // namespace
Window::Window(Fields f, QString home, bool isDemo) : local(home), store(f), demo(isDemo) {
    dir = demo ? local : cfg.value("path", local).toString();
    me = demo ? "林予安"
              : cfg.value("me", qEnvironmentVariable("USERNAME", qEnvironmentVariable("USER", "本機使用者")))
                    .toString();
    members = cfg.value("members").toStringList();
    cols = demo ? QStringList{} : cfg.value("columns").toStringList();
    if (cols.isEmpty() || cols.first() != "評審單號")
        cols = Record::columns().mid(0, 6);
    worker->moveToThread(&io);
    connect(&io, &QThread::finished, worker, &QObject::deleteLater);
    io.start();
    setWindowTitle(demo ? "AIOA  ·  範例工作區" : "AIOA  ·  評審工作台");
    controls();
    resize(QSize(1360, 835).boundedTo(screen()->availableGeometry().size() - QSize(30, 65)));
    setMinimumSize(925, 550);
    if (!demo && !cfg.value("geometry").toByteArray().isEmpty())
        restoreGeometry(cfg.value("geometry").toByteArray());
    if (!demo && !cfg.value("split").toByteArray().isEmpty())
        split->restoreState(cfg.value("split").toByteArray());
    oa.message = [this](QString s) { message(s); };
    oa.captcha = [this](QByteArray b) { return Dialogs::captcha(this, b); };
    if (!demo && QSystemTrayIcon::isSystemTrayAvailable()) {
        tray = new QSystemTrayIcon(brand(), this);
        tray->setToolTip("AIOA 評審工作台");
        tray->show();
        auto mine = [this] {
            showNormal();
            raise();
            activateWindow();
            group->button(4)->click();
        };
        connect(tray, &QSystemTrayIcon::messageClicked, this, mine);
        connect(tray, &QSystemTrayIcon::activated, this, [mine](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::DoubleClick)
                mine();
        });
    }
    connect(&timer, &QTimer::timeout, this, [this] {
        if (!working && !oa.busy() && !batch && !QApplication::activeModalWidget())
            reload();
    });
    timer.start(12000);
    status();
    reload(true);
}
Window::~Window() {
    io.quit();
    io.wait();
}
void Window::closeEvent(QCloseEvent *ev) {
    if (working || batch || oa.busy()) {
        message("尚有操作進行中，請先停止查詢或等候儲存完成。");
        ev->ignore();
        return;
    }
    if (!demo) {
        cfg.setValue("geometry", saveGeometry());
        cfg.setValue("split", split->saveState());
        cfg.setValue("header", table->horizontalHeader()->saveState());
    }
    ev->accept();
}
void Window::controls() {
    auto root = new QWidget;
    root->setObjectName("body");
    setCentralWidget(root);
    auto outer = new QVBoxLayout(root);
    outer->setSpacing(0);
    outer->setContentsMargins(0, 0, 0, 0);
    auto top = new QWidget;
    top->setObjectName("top");
    auto nav = new QHBoxLayout(top);
    nav->setContentsMargins(24, 13, 24, 13);
    nav->setSpacing(12);
    auto logo = new QLabel;
    logo->setPixmap(brand().pixmap(35, 35));
    nav->addWidget(logo);
    nav->addWidget(label("AIOA", "brand"));
    nav->addSpacing(4);
    nav->addWidget(label("評審工作台", "subtitle"));
    nav->addStretch();
    if (demo)
        nav->addWidget(label("範例模式 · 結束後清除", "warning"));
    nav->addWidget(notice);
    nav->addWidget(auth);
    nav->addSpacing(8);
    nav->addWidget(identity);
    outer->addWidget(top);
    auto body = new QVBoxLayout;
    body->setContentsMargins(23, 20, 23, 11);
    body->setSpacing(13);
    outer->addLayout(body, 1);
    auto head = new QHBoxLayout;
    head->setSpacing(10);
    head->addWidget(label("評審資料庫", "title"));
    head->addWidget(total);
    head->addSpacing(6);
    head->addWidget(location);
    head->addStretch();
    refresh->setToolTip("重新擷取選取項目的 OA 需求及意見");
    head->addWidget(refresh);
    head->addWidget(exportBtn);
    auto add = button("新增評審  ▾", "plus", "primary");
    head->addWidget(add);
    body->addLayout(head);
    auto menu = new QMenu(add);
    add->setMenu(menu);
    menu->addAction("從 OA 查詢單號…", this,
                    [this] {
                        if (!ready())
                            return;
                        auto ids = Dialogs::numbers(this);
                        if (!ids.isEmpty())
                            ensureLogin([this, ids] { start(ids); });
                    })
        ->setEnabled(!demo);
    menu->addAction("手動新增與指派…", this, [this] { editRecord(true); });
    menu->addAction("匯入 JSON / JSONL…", this, [this] { importFile(); });
    auto ex = new QMenu(exportBtn);
    exportBtn->setMenu(ex);
    ex->addAction("選取記錄 · 完整 JSON", this, [this] { exportSelected(false); });
    ex->addAction("有效訓練樣本 · JSONL", this, [this] { exportSelected(true); });
    connect(refresh, &QPushButton::clicked, this, [this] {
        if (!ready())
            return;
        auto ids = idsOf(selected());
        if (!ids.isEmpty())
            ensureLogin([this, ids] { start(ids); });
    });
    connect(auth, &QPushButton::clicked, this, [this] {
        if (!ready())
            return;
        if (oa.online()) {
            oa.logout();
            status();
            message("已清除本次 OA 工作階段。");
        } else
            login();
    });
    connect(identity, &QPushButton::clicked, this, [this] { configure(); });
    auth->setEnabled(!demo);
    if (demo)
        identity->setEnabled(false);
    auto tools = new QHBoxLayout;
    tools->setSpacing(3);
    for (int i = 0; i < views().size(); i++) {
        auto b = button(views()[i], "", "pill");
        b->setCheckable(true);
        group->addButton(b, i);
        tools->addWidget(b);
        if (i == 0)
            b->setChecked(true);
    }
    tools->addStretch();
    search->setPlaceholderText("搜尋單號、客戶、負責人或內容");
    search->setMinimumWidth(165);
    search->setMaximumWidth(305);
    search->setClearButtonEnabled(true);
    search->addAction(glyph("search"), QLineEdit::LeadingPosition);
    tools->addWidget(search, 4);
    tools->addSpacing(6);
    auto columns = button("欄位", "columns");
    tools->addWidget(columns);
    body->addLayout(tools);
    connect(columns, &QPushButton::clicked, this, [this] {
        if (!ready())
            return;
        if (Dialogs::columns(this, cols, model.items)) {
            if (!demo) {
                cfg.setValue("columns", cols);
                cfg.remove("header");
            }
            auto current = model.items;
            updateRows(current);
            setColumns(false);
        }
    });
    auto delay = new QTimer(this);
    delay->setSingleShot(true);
    delay->setInterval(160);
    connect(search, &QLineEdit::textChanged, this, [delay] { delay->start(); });
    connect(delay, &QTimer::timeout, this, &Window::filterNow);
    connect(group, &QButtonGroup::idClicked, this, [this] { filterNow(); });
    auto left = panel();
    left->setMinimumWidth(510);
    auto library = new QVBoxLayout(left);
    library->setContentsMargins(1, 6, 1, 0);
    library->setSpacing(0);
    model.replace({}, cols);
    filter.setSourceModel(&model);
    filter.setSortRole(Qt::UserRole);
    filter.me = me;
    table->setModel(&filter);
    table->setItemDelegate(new CellStyle(table));
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setShowGrid(false);
    table->setMouseTracking(true);
    table->setWordWrap(false);
    table->setSortingEnabled(true);
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->sortByColumn(-1, Qt::AscendingOrder);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(46);
    auto header = table->horizontalHeader();
    header->setSectionsMovable(true);
    header->setMinimumSectionSize(72);
    header->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    header->setHighlightSections(false);
    header->setSortIndicatorClearable(true);
    setColumns(!demo);
    pages->addWidget(table);
    auto empty = new QWidget;
    empty->setObjectName("emptyPage");
    empty->setStyleSheet("QWidget#emptyPage{background:white;}");
    auto center = new QVBoxLayout(empty);
    center->setAlignment(Qt::AlignCenter);
    center->setSpacing(14);
    auto mark = label("");
    mark->setPixmap(brand().pixmap(50, 50));
    center->addWidget(mark, 0, Qt::AlignCenter);
    center->addWidget(label("建立你的第一筆評審", "heading"), 0, Qt::AlignCenter);
    center->addWidget(label("從 OA 輸入單號，或先手動建立記錄並指派指南。", "muted"), 0, Qt::AlignCenter);
    auto row = new QHBoxLayout;
    auto manual = button("手動建立", "plus");
    row->addWidget(manual);
    auto sample = button("開啟範例工作區", "folder", "accent");
    row->addWidget(sample);
    sample->setVisible(!demo);
    connect(manual, &QPushButton::clicked, this, [this] { editRecord(true); });
    connect(sample, &QPushButton::clicked, this,
            [] { QProcess::startDetached(QCoreApplication::applicationFilePath(), {"--demo"}); });
    center->addLayout(row);
    pages->addWidget(empty);
    auto zero = label("沒有符合的評審，請調整關鍵字或篩選條件。", "muted");
    zero->setAlignment(Qt::AlignCenter);
    pages->addWidget(zero);
    library->addWidget(pages, 1);
    library->addWidget(rule());
    auto foot = new QHBoxLayout;
    foot->setContentsMargins(15, 10, 15, 10);
    foot->addWidget(summary);
    foot->addStretch();
    foot->addWidget(label("雙擊編輯分工    Ctrl / Shift 多選", "tiny"));
    library->addLayout(foot);
    auto right = panel();
    right->setMinimumWidth(302);
    auto detail = new QVBoxLayout(right);
    detail->setContentsMargins(19, 15, 19, 12);
    detail->setSpacing(9);
    auto name = new QHBoxLayout;
    name->addWidget(number, 1);
    name->addWidget(copy);
    detail->addLayout(name);
    number->setTextInteractionFlags(Qt::TextSelectableByMouse);
    customer->setWordWrap(true);
    customer->setMaximumHeight(58);
    customer->setTextInteractionFlags(Qt::TextSelectableByMouse);
    copy->setToolTip("複製評審單號");
    detail->addWidget(customer);
    detail->addWidget(date);
    detail->addSpacing(4);
    detail->addWidget(rule());
    auto tasks = new QHBoxLayout;
    tasks->addWidget(label("指南分工", "subtitle"));
    tasks->addStretch();
    tasks->addWidget(edit);
    detail->addLayout(tasks);
    owners->setTextFormat(Qt::RichText);
    owners->setWordWrap(true);
    owners->setTextInteractionFlags(Qt::TextSelectableByMouse);
    owners->setMaximumHeight(135);
    detail->addWidget(owners);
    for (auto b : {demand, opinions, history}) {
        b->setOpenExternalLinks(false);
        b->setOpenLinks(false);
        b->setFrameShape(QFrame::NoFrame);
        b->document()->setDocumentMargin(1);
    }
    tabs->addTab(demand, "需求資料");
    tabs->addTab(opinions, "評審意見");
    tabs->addTab(history, "歷程");
    detail->addWidget(tabs, 1);
    split->setHandleWidth(15);
    split->setChildrenCollapsible(false);
    split->addWidget(left);
    split->addWidget(right);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 0);
    split->setSizes({910, 380});
    body->addWidget(split, 1);
    auto bottom = new QHBoxLayout;
    feedback->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    bottom->addWidget(feedback, 1);
    bottom->addWidget(cancel);
    cancel->hide();
    auto rescan = button("重新整理", "refresh", "flat");
    rescan->setToolTip("重新讀取工作區  F5");
    bottom->addWidget(rescan);
    body->addLayout(bottom);
    connect(cancel, &QPushButton::clicked, this, [this] {
        stopping = true;
        oa.cancel();
        status();
    });
    connect(rescan, &QPushButton::clicked, this, [this] {
        if (ready())
            reload(true);
    });
    connect(edit, &QPushButton::clicked, this, [this] { editRecord(false); });
    connect(table, &QTableView::doubleClicked, this, [this] { editRecord(false); });
    connect(table->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { showDetails(); });
    connect(table->selectionModel(), &QItemSelectionModel::currentChanged, this, [this] { showDetails(); });
    connect(copy, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(number->text());
        message("已複製評審單號。");
    });
    auto shortcut = [this](QKeySequence key, std::function<void()> fn) {
        auto s = new QShortcut(key, this);
        connect(s, &QShortcut::activated, this, fn);
    };
    shortcut(QKeySequence::Find, [this] {
        search->setFocus();
        search->selectAll();
    });
    shortcut(QKeySequence::New, [this] { editRecord(true); });
    shortcut(QKeySequence("Ctrl+E"), [this] { exportSelected(false); });
    shortcut(QKeySequence("F5"), [this] {
        if (ready())
            reload(true);
    });
    shortcut(QKeySequence("F2"), [this] { editRecord(false); });
    auto cp = new QShortcut(QKeySequence::Copy, table);
    cp->setContext(Qt::WidgetShortcut);
    connect(cp, &QShortcut::activated, this,
            [this] { QApplication::clipboard()->setText(idsOf(selected()).join('\n')); });
    pages->setCurrentIndex(1);
    showDetails();
}
void Window::setColumns(bool restore) {
    const QList<int> widths = {161, 170, 103, 108, 108, 118, 116, 99, 154, 150};
    for (int i = 0; i < cols.size(); ++i)
        table->setColumnWidth(i, widths.value(Record::columns().indexOf(cols[i]), 150));
    if (restore && !cfg.value("header").toByteArray().isEmpty())
        table->horizontalHeader()->restoreState(cfg.value("header").toByteArray());
    table->horizontalHeader()->setStretchLastSection(true);
}
QList<Record> Window::selected() const {
    QList<Record> result;
    auto rows = table->selectionModel()->selectedRows();
    std::sort(rows.begin(), rows.end(), [](auto a, auto b) { return a.row() < b.row(); });
    for (auto i : rows)
        if (i.isValid())
            result << model.items.at(filter.mapToSource(i).row());
    return result;
}
void Window::showDetails() {
    auto rows = selected();
    int n = int(rows.size());
    summary->setText(QString("顯示 %1 筆    已選 %2 筆").arg(filter.rowCount()).arg(n));
    edit->setEnabled(n > 0);
    edit->setText(n > 1 ? QString("批次指派 (%1)").arg(n) : QString("編輯分工"));
    exportBtn->setEnabled(n > 0);
    refresh->setEnabled(n > 0 && !demo);
    copy->setEnabled(n > 0);
    if (rows.isEmpty()) {
        number->setText("評審詳情");
        customer->setText("尚未選取評審");
        date->clear();
        owners->setText("選取左側記錄即可檢視分工。");
        demand->clear();
        opinions->clear();
        history->clear();
        return;
    }
    auto r = rows.first();
    auto i = table->currentIndex();
    if (i.isValid() && table->selectionModel()->isSelected(i))
        r = model.items.at(filter.mapToSource(i).row());
    number->setText(r.id);
    customer->setText(r.customer.isEmpty() ? "未提供客戶名稱" : r.customer);
    customer->setToolTip(html(r.customer));
    date->setText("匯入於 " + localTime(r.imported) +
                  (r.requestId.isEmpty() ? QString() : "   ·   ID " + r.requestId));
    auto person = [](QString role, QString value, bool done) {
        return "<tr><td width='21%' style='color:#617289'>" + role + "</td><td width='50%'><b>" +
               (value.isEmpty() ? QString("未指派") : html(value)) +
               "</b></td><td align='right' style='color:" +
               QString(done              ? "#08815e"
                       : value.isEmpty() ? "#9b5c14"
                                         : "#265bc8") +
               "'>" +
               (done              ? "已完成"
                : value.isEmpty() ? "待指派"
                                  : "編寫中") +
               "</td></tr>";
    };
    auto line = "<table width='100%' cellspacing='0' cellpadding='4'>" + person("電氣", r.electric, r.eDone) +
                person("結構", r.mechanical, r.mDone) + "</table>";
    if (!r.due.isEmpty())
        line += QString("<p style='color:%1;font-size:13px;margin:6px 0'>%2%3</p>")
                    .arg(r.overdue() ? "#b64429" : "#65768e", r.overdue() ? "已逾期   " : "截止日期   ",
                         html(r.due));
    owners->setText(line);
    demand->setHtml((r.note.isEmpty() ? QString() : detailHtml({{"分工備註", r.note}}, "")) +
                    detailHtml(r.demand, "尚未擷取需求，可選取此單並按「更新 OA」。"));
    opinions->setHtml(detailHtml(r.opinions, "尚無評審意見。"));
    QString log;
    for (qsizetype j = r.history.size(); j-- > 0;) {
        auto a = r.history.at(j).toObject();
        log += "<p style='color:#65768e;font-size:12px;margin-bottom:3px'>" +
               html(localTime(a["at"].toString())) + "  ·  " + html(a["by"].toString()) +
               "</p><p style='margin-top:0'>" + html(a["action"].toString()) + "</p>";
    }
    history->setHtml(log);
}
void Window::filterNow() {
    filter.apply(group->checkedId(), search->text(), me);
    pages->setCurrentIndex(model.items.isEmpty() ? 1 : filter.rowCount() == 0 ? 2 : 0);
    if (filter.rowCount() > 0 && table->selectionModel()->selectedRows().isEmpty())
        table->selectRow(0);
    showDetails();
}
void Window::updateRows(QList<Record> items, QString focus) {
    QStringList wanted = focus.isEmpty() ? idsOf(selected()) : QStringList{focus};
    QSet<QString> keep(wanted.begin(), wanted.end());
    auto scroll = table->verticalScrollBar()->value();
    if (!focus.isEmpty()) {
        search->clear();
        group->button(0)->setChecked(true);
    }
    QSignalBlocker blocked(table->selectionModel());
    model.replace(std::move(items), cols);
    filter.apply(group->checkedId(), search->text(), me);
    total->setText(QString::number(model.items.size()));
    for (int i = 0; i < views().size(); ++i) {
        int count = 0;
        for (const auto &r : std::as_const(model.items))
            if (filter.matches(r, i))
                ++count;
        group->button(i)->setText(views()[i] + "  " + QString::number(count));
    }
    auto sm = table->selectionModel();
    sm->clear();
    for (int i = 0; i < filter.rowCount() && !keep.isEmpty(); ++i) {
        auto pos = filter.index(i, 0);
        if (!keep.remove(pos.data().toString()))
            continue;
        if (!sm->currentIndex().isValid())
            sm->setCurrentIndex(pos, QItemSelectionModel::NoUpdate);
        sm->select(pos, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    filterNow();
    if (focus.isEmpty())
        table->verticalScrollBar()->setValue(scroll);
    else if (table->currentIndex().isValid())
        table->scrollTo(table->currentIndex());
}
