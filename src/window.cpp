#include "window.h"
#include "dialogs.h"
#include "endpoints.h"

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
QString detailRow(const QString &key, const QJsonValue &value) {
    auto v = joinValue(value);
    if (v.isEmpty())
        v = "尚未填写";
    return "<p style='font-size:12px;color:#667891;margin:12px 0 3px 0'>" + html(key) +
           "</p><p style='font-size:14px;color:#172d4c;margin:0 0 12px 0'>" + html(v) + "</p>";
}
QString detailHtml(const QJsonObject &obj, QString empty) {
    QString out;
    for (auto it = obj.begin(); it != obj.end(); ++it)
        out += detailRow(it.key(), it.value());
    return out.isEmpty() ? "<p style='color:#65768e'>" + empty + "</p>" : out;
}
} // namespace
Window::Window(Fields f, QString home, bool isDemo)
    : local(home), store(std::make_shared<Store>(f)), demo(isDemo) {
    dir = demo ? local : cfg.value("path").toString();
    if (dir.isEmpty()) {
#ifdef Q_OS_WIN
        dir = Endpoints::defaultWorkspace();
#else
        dir = local;
#endif
    }
    me = demo ? "林予安" : QString();
    cols = Record::columns().mid(0, 6);
    worker->moveToThread(&io);
    connect(&io, &QThread::finished, worker, &QObject::deleteLater);
    io.start();
    setWindowTitle(demo ? "AIOA · 智能自动化办公（示例）" : "AIOA · 智能自动化办公");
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
        tray->setToolTip("AIOA · 智能自动化办公");
        tray->show();
        auto mine = [this] {
            showNormal();
            raise();
            activateWindow();
            if (trayMail && !userId.isEmpty())
                openInbox();
            else
                openMyTasks();
        };
        connect(tray, &QSystemTrayIcon::messageClicked, this, mine);
        connect(tray, &QSystemTrayIcon::activated, this, [mine](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::DoubleClick)
                mine();
        });
    }
    connect(&timer, &QTimer::timeout, this, [this] {
        checkMailbox();
        if (!working && !scan.busy() && !oa.busy() && !batch && !QApplication::activeModalWidget())
            reload();
    });
    timer.start(12000);
    status();
    reload(true);
}
void Window::stopReads() {
    timer.stop();
    scan.cancel();
    mailRead.cancel();
}
Window::~Window() {
    stopReads();
    io.quit();
    io.wait();
}
void Window::closeEvent(QCloseEvent *ev) {
    if (working) {
        closeAfterSave = true;
        message("正在处理数据，完成后将自动关闭。");
        ev->ignore();
        return;
    }
    closing = true;
    stopReads();
    stopping = true;
    oa.shutdown();
    if (tray)
        tray->hide();
    if (!demo) {
        cfg.setValue("geometry", saveGeometry());
        cfg.setValue("split", split->saveState());
        cfg.setValue(columnGroup + "/header", table->horizontalHeader()->saveState());
    }
    ev->accept();
}
QWidget *Window::reviewPage() {
    auto page = new QWidget;
    auto body = new QVBoxLayout(page);
    body->setContentsMargins(23, 12, 23, 10);
    body->setSpacing(9);
    // 将两行工具栏与各自的面板放入同一分隔区，拖动分隔线时仍对齐。
    auto column = [this](QHBoxLayout *top, QHBoxLayout *bottom, QWidget *panel) {
        auto box = new QWidget;
        auto layout = new QVBoxLayout(box);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(9);
        for (auto row : {top, bottom}) {
            auto slot = new QWidget;
            slot->setFixedHeight(40);
            row->setContentsMargins(0, 0, 0, 0);
            slot->setLayout(row);
            layout->addWidget(slot);
        }
        layout->addWidget(panel, 1);
        split->addWidget(box);
    };
    peopleBar->hide();
    auto categoriesRow = reviewActions();
    auto filtersRow = reviewFilters();
    column(categoriesRow, filtersRow, reviewList());
    auto searches = new QHBoxLayout;
    searches->setSpacing(8);
    searches->addWidget(business, 2);
    searches->addWidget(search, 3);
    ownerSlot->addWidget(peopleBar, 1);
    column(ownerSlot, searches, reviewDetails());
    split->setHandleWidth(15);
    split->setChildrenCollapsible(false);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 0);
    split->setSizes({910, 380});
    body->addWidget(split, 1);
    connect(edit, &QPushButton::clicked, this, [this] { editRecord(false); });
    connect(table, &QTableView::clicked, this, [this] {
        if (!changePanel->isHidden())
            tabs->setCurrentIndex(4);
    });
    connect(table, &QTableView::doubleClicked, this, [this] { editRecord(false); });
    connect(table->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { showDetails(); });
    connect(table->selectionModel(), &QItemSelectionModel::currentChanged, this, [this] { showDetails(); });
    connect(copy, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(number->property("mark").toString());
        message("已复制评审单号。");
    });
    bindReviewShortcuts(page);
    pages->setCurrentIndex(1);
    showDetails();
    return page;
}

QHBoxLayout *Window::reviewActions() {
    auto head = new QHBoxLayout;
    head->setSpacing(7);
    addCategories(head);
    head->addStretch();
    return head;
}

QHBoxLayout *Window::reviewFilters() {
    auto tools = new QHBoxLayout;
    tools->setSpacing(2);
    for (int i = 0; i < views().size(); i++) {
        auto b = button(views()[i], "", "pill");
        b->setCheckable(true);
        group->addButton(b, i);
        tools->addWidget(b);
        if (i == 0)
            b->setChecked(true);
    }
    tools->addSpacing(4);
    columns->setStyleSheet("padding:6px 7px;");
    kindFilter->setStyleSheet("padding:6px 6px;font-size:13px;");
    tools->addWidget(columns);
    tools->addWidget(kindFilter);
    tools->addStretch();
    kindFilter->setToolTip("切换需求类型，全部 → 绕线 → 性能 → 全部");
    connect(kindFilter, &QPushButton::clicked, this, [this] {
        filter.kind = filter.kind.isEmpty() ? "绕线" : filter.kind == "绕线" ? "性能" : "";
        kindFilter->setText("类型 · " + (filter.kind.isEmpty() ? QString("全部") : filter.kind));
        updateCounts();
        filterNow();
    });
    search->setObjectName("guideSearch");
    search->setPlaceholderText("搜索内容");
    search->setToolTip("搜索单号、客户、负责人或内容");
    search->setMinimumWidth(165);
    search->setClearButtonEnabled(true);
    search->addAction(glyph("search"), QLineEdit::LeadingPosition);
    tools->setContentsMargins(0, 0, 0, 0);
    connect(columns, &QPushButton::clicked, this, [this] {
        if (!ready())
            return;
        QList<Record> source;
        const auto type = ReviewType(categories->checkedId());
        for (const auto &record : std::as_const(model.items)) {
            const bool production = reviewType(record.id) == ReviewType::Production;
            if (type == ReviewType::All || (type == ReviewType::Production) == production)
                source << record;
        }
        if (Dialogs::columns(this, cols, source, defaultColumns(), admin, type == ReviewType::Production)) {
            cfg.setValue(columnGroup + "/columns", cols);
            cfg.remove(columnGroup + "/header");
            updateRows(workspaceRows);
            setColumns(false);
        }
    });
    auto delay = new QTimer(this);
    delay->setSingleShot(true);
    delay->setInterval(160);
    connect(search, &QLineEdit::textChanged, this, [delay] { delay->start(); });
    connect(delay, &QTimer::timeout, this, &Window::filterNow);
    connect(group, &QButtonGroup::idClicked, this, [this] { filterNow(); });
    return tools;
}

QWidget *Window::reviewList() {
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
#if QT_VERSION >= QT_VERSION_CHECK(6, 1, 0)
    header->setSortIndicatorClearable(true);
#endif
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
    center->addWidget(emptyTitle, 0, Qt::AlignCenter);
    center->addWidget(emptyHint, 0, Qt::AlignCenter);
    emptyHint->hide();
    pages->addWidget(empty);
    auto zero = label("没有符合的评审，请调整关键字或筛选条件。", "muted");
    zero->setAlignment(Qt::AlignCenter);
    pages->addWidget(zero);
    library->addWidget(pages, 1);
    library->addWidget(rule());
    auto foot = new QHBoxLayout;
    foot->setContentsMargins(15, 10, 15, 10);
    foot->addWidget(location);
    foot->addSpacing(10);
    foot->addWidget(summary);
    foot->addStretch();
    foot->addWidget(roleHint);
    library->addLayout(foot);
    return left;
}

QWidget *Window::reviewDetails() {
    auto right = panel();
    right->setMinimumWidth(347);
    auto detail = new QVBoxLayout(right);
    detail->setContentsMargins(15, 15, 15, 12);
    detail->setSpacing(6);
    auto name = new QHBoxLayout;
    name->addWidget(number, 1);
    name->addWidget(copy);
    name->addWidget(refreshOne);
    refreshOne->setObjectName("refreshReview");
    refreshOne->setToolTip("只更新当前评审的 OA 内容");
    connect(refreshOne, &QPushButton::clicked, this, [this] {
        const auto rows = selected();
        if (demo || !requireAdmin() || rows.size() != 1 || rows.first().reviewNumber().isEmpty())
            return;
        ensureLogin([this, record = rows.first()] { updateReviews(&record); });
    });
    detail->addLayout(name);
    number->setWordWrap(true);
    number->setObjectName("reviewLink");
    number->setStyleSheet("color:#2454c6;font-size:14px;font-weight:600;");
    number->setTextFormat(Qt::RichText);
    number->setTextInteractionFlags(Qt::TextBrowserInteraction);
    number->setOpenExternalLinks(false);
    connect(number, &QLabel::linkActivated, this, [this] { openReview(); });
    customer->setWordWrap(true);
    customer->setMaximumHeight(58);
    customer->setTextInteractionFlags(Qt::TextSelectableByMouse);
    copy->setToolTip("复制评审单号");
    detail->addWidget(customer);
    detail->addWidget(rule());
    auto tasks = new QHBoxLayout;
    tasks->addWidget(label("指南分工", "subtitle"));
    tasks->addStretch();
    tasks->addWidget(edit);
    tasks->addWidget(notify);
    connect(notify, &QPushButton::clicked, this, [this] { notifyOwners(); });
    detail->addLayout(tasks);
    owners->setTextFormat(Qt::RichText);
    owners->setWordWrap(true);
    owners->setTextInteractionFlags(Qt::TextSelectableByMouse);
    owners->setMaximumHeight(196);
    detail->addWidget(owners);
    for (auto b : {demand, opinions, history}) {
        b->setOpenExternalLinks(false);
        b->setOpenLinks(false);
        b->setFrameShape(QFrame::NoFrame);
        b->document()->setDocumentMargin(1);
    }
    tabs->addTab(demand, "需求数据");
    tabs->addTab(opinions, "评审意见");
    auto filePage = new QWidget;
    auto fileLayout = new QVBoxLayout(filePage);
    fileLayout->setContentsMargins(0, 8, 0, 0);
    files->setWordWrap(true);
    files->setTextElideMode(Qt::ElideMiddle);
    fileLayout->addWidget(files);
    fileLayout->addWidget(viewFile);
    connect(viewFile, &QPushButton::clicked, this, &Window::openFile);
    connect(files, &QListWidget::itemDoubleClicked, this, [this] { openFile(); });
    tabs->addTab(filePage, "附件");
    tabs->addTab(history, "历程");
    auto notePage = new QWidget;
    auto noteLayout = new QVBoxLayout(notePage);
    noteLayout->setContentsMargins(0, 8, 0, 0);
    noteView->setObjectName("noteContents");
    noteView->setReadOnly(true);
    noteView->setPlaceholderText("暂无备注，所有成员均可编辑。");
    auto noteLine = new QHBoxLayout;
    noteLine->addWidget(noteView, 1);
    noteLine->addWidget(noteEdit, 0, Qt::AlignTop);
    noteLayout->addLayout(noteLine, 1);
    connect(noteEdit, &QPushButton::clicked, this, &Window::editNote);
    auto options = new QVBoxLayout(changePanel);
    options->setContentsMargins(0, 0, 0, 0);
    options->setSpacing(6);
    options->addWidget(compare);
    connect(compare, &QPushButton::clicked, this, [this] { tabs->setCurrentWidget(opinions); });
    options->addWidget(reopen);
    options->addWidget(remind);
    options->addWidget(ignoreChange);
    ignoreChange->setToolTip("仅清除选中评审的本次提醒，保留当前意见、分工和进度，不发送消息");
    connect(ignoreChange, &QPushButton::clicked, this, [this] {
        if (!requireAdmin())
            return;
        const auto rows = selected();
        if (rows.isEmpty())
            return;
        if (rows.size() == 1) {
            if (rows.first().hasChanges())
                resolveChange(rows.first(), WriteMode::IgnoreChange);
            return;
        }
        auto report = std::make_shared<Report>();
        run(
            [this, rows, report, path = dir, actor = me] {
                for (const auto &r : rows) {
                    if (!r.hasChanges())
                        continue;
                    try {
                        store->save(path, r, WriteMode::IgnoreChange, actor);
                        ++report->saved;
                    } catch (const QString &error) {
                        report->issues << r.id + "  " + error;
                    }
                }
            },
            [this, report](QString error) {
                if (!error.isEmpty() || !report->issues.isEmpty())
                    Dialogs::info(this, "部分变更未处理",
                                  error.isEmpty() ? "记录有更新或保存失败，请重新核对。" : error,
                                  report->issues);
                reload(true, {}, QString("已忽略 %1 条评审的本次变更。").arg(report->saved));
            });
    });
    connect(reopen, &QPushButton::clicked, this, &Window::reopenGuide);
    connect(remind, &QPushButton::clicked, this, [this] { notifyOwners(true); });
    noteLayout->addWidget(changePanel);
    noteView->setMinimumHeight(46);
    auto scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(notePage);
    scroll->setStyleSheet("QScrollArea, QScrollArea > QWidget > QWidget {background:white;}");
    tabs->addTab(scroll, "备注内容");
    detail->addWidget(tabs, 1);
    return right;
}

void Window::bindReviewShortcuts(QWidget *page) {
    auto shortcut = [this, page](QKeySequence key, std::function<void()> fn) {
        auto s = new QShortcut(key, page);
        s->setContext(Qt::WindowShortcut);
        connect(s, &QShortcut::activated, this, fn);
    };
    shortcut(QKeySequence::Find, [this] {
        search->setFocus();
        search->selectAll();
    });
    shortcut(QKeySequence("F5"), [this] {
        if (ready())
            reload(true);
    });
    shortcut(QKeySequence("F2"), [this] { editRecord(false); });
    auto cp = new QShortcut(QKeySequence::Copy, table);
    cp->setContext(Qt::WidgetShortcut);
    connect(cp, &QShortcut::activated, this, [this] {
        QStringList numbers;
        for (const auto &row : selected()) {
            const auto mark = row.reviewNumber();
            if (!mark.isEmpty())
                numbers << mark;
        }
        if (!numbers.isEmpty())
            QApplication::clipboard()->setText(numbers.join('\n'));
    });
}

QStringList Window::defaultColumns() const {
    auto out = Record::columns().mid(0, 6);
    out << "需求类型";
    const auto type = ReviewType(categories->checkedId());
    if (type == ReviewType::Production)
        return Record::productionDefaults();
    if (type != ReviewType::All) {
        out << "订单数量" << "订单状态" << "指南最晚下发日期";
        if (admin)
            out << "订单金额";
    }
    return out;
}
void Window::setColumns(bool restore) {
    const QList<int> widths = {161, 170, 103, 108, 108, 118, 116, 99, 154, 150};
    const bool production = ReviewType(categories->checkedId()) == ReviewType::Production;
    static const QHash<QString, int> productionWidths{{"评审单号", 186},         {"是否已升级指南", 144},
                                                      {"指南或方案缺陷类", 165}, {"设计问题描述（汇总）", 242},
                                                      {"指南漏料", 108},         {"设计缺陷", 108},
                                                      {"结构责任人", 120},       {"电气责任人", 120},
                                                      {"工艺要求处理措施", 235}, {"要求完成时间", 144}};
    auto header = table->horizontalHeader();
    header->setStretchLastSection(false);
    for (int i = 0; i < cols.size(); ++i) {
        int width = widths.value(Record::columns().indexOf(cols[i]), 150);
        table->setColumnWidth(i, production ? productionWidths.value(cols[i], width) : width);
    }
    auto state = cfg.value(columnGroup + "/header").toByteArray();
    if (!restore || state.isEmpty() || !header->restoreState(state)) {
        for (int i = 0; i < header->count(); ++i)
            if (header->visualIndex(i) != i)
                header->moveSection(header->visualIndex(i), i);
    }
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
    summary->setText(QString("显示 %1 条    已选 %2 条").arg(filter.rowCount()).arg(n));
    edit->setEnabled(admin && n > 0);
    noteEdit->setEnabled(n == 1);
    const bool pending = n == 1 && !GuideNotice::pending(rows.first()).isEmpty();
    notify->setEnabled(admin && pending && !demo);
    notify->setToolTip(demo      ? "示例模式不发送站内消息"
                       : pending ? "预览并通知尚未完成指南的负责人"
                                 : "请选择一条已指派且尚未完成的评审");
    edit->setText(n > 1 ? QString("批量指派 (%1)").arg(n) : QString("编辑分工"));
    const bool changed = n == 1 && rows.first().hasChanges();
    const bool newlyVisible = changed && changePanel->isHidden();
    const bool multiple = admin && n > 1 && std::all_of(rows.cbegin(), rows.cend(), [](const Record &r) {
                              return r.hasChanges();
                          });
    changePanel->setVisible(changed || multiple);
    compare->setVisible(changed);
    reopen->setVisible(changed);
    remind->setVisible(changed);
    ignoreChange->setVisible(admin && (changed || multiple));
    ignoreChange->setText(multiple ? QString("一键忽略选中的 %1 条变更").arg(n) : "一键忽略本次变更");
    if (multiple)
        tabs->setCurrentIndex(4);
    reopen->setEnabled(changed && admin);
    remind->setEnabled(changed && admin && !demo);
    if (changed) {
        const auto &record = rows.first();
        if (number->property("rowId").toString() != record.id || newlyVisible)
            tabs->setCurrentIndex(4);
        const auto title = record.changeTitle();
        compare->setText(title.contains("、") ? QString("共 %1 项变更 · 查看对比").arg(title.count("、") + 1)
                                             : title + "已变更 · 查看对比");
        compare->setToolTip(title + "已变更，点击查看前后对比");
    }
    files->clear();
    tabs->setTabText(2, "附件");
    viewFile->setEnabled(false);
    copy->setEnabled(n > 0);
    refreshOne->setVisible(admin && !demo && n == 1 && !rows.first().reviewNumber().isEmpty());
    if (rows.isEmpty()) {
        number->setProperty("rowId", {});
        number->setProperty("mark", {});
        number->setToolTip({});
        number->setText("指南详情");
        customer->setText("尚未选择评审");
        owners->setMinimumHeight(0);
        owners->setToolTip({});
        owners->setText("选择左侧记录即可查看分工。");
        demand->clear();
        opinions->clear();
        history->clear();
        noteView->clear();
        return;
    }
    auto r = rows.first();
    auto i = table->currentIndex();
    if (i.isValid() && table->selectionModel()->isSelected(i))
        r = model.items.at(filter.mapToSource(i).row());
    for (const auto &f : r.attachments) {
        auto item = new QListWidgetItem(f.name + (f.size.isEmpty() ? QString() : "  ·  " + f.size), files);
        item->setToolTip(f.name.toHtmlEscaped());
    }
    tabs->setTabText(2, QString("附件 %1").arg(r.attachments.size()));
    if (files->count()) {
        files->setCurrentRow(0);
        viewFile->setEnabled(n == 1 && !demo);
        viewFile->setText(n == 1 ? "查看附件" : "请单选一条指南");
    } else
        viewFile->setText(reviewType(r.id) == ReviewType::Production ? "暂无附件" : "暂无附件，可更新评审");
    noteView->setPlainText(r.note);
    const auto mark = r.reviewNumber();
    const bool link = n == 1 && !demo && !mark.isEmpty();
    number->setProperty("rowId", r.id);
    number->setProperty("mark", mark);
    number->setText(link ? "<a href='review' style='color:#2454c6'>" + mark.toHtmlEscaped() + "</a>"
                         : mark.isEmpty() ? QString("未提供评审单号") : mark.toHtmlEscaped());
    number->setToolTip(link ? "用当前 OA 登录会话打开评审网页" : html(mark));
    copy->setEnabled(!mark.isEmpty());
    copy->setEnabled(!mark.isEmpty());
    customer->setText(r.customer.isEmpty() ? "未提供客户名称" : r.customer);
    customer->setToolTip(html(r.customer));
    const auto date =
        "导入于 " + localTime(r.imported) + (r.requestId.isEmpty() ? QString() : "   ·   ID " + r.requestId);
    auto person = [&](QString role, QString value, bool done) {
        auto estimate = r.field(role + "用时");
        if (!estimate.isEmpty())
            estimate = "<span style='font-size:12px;color:#617289'>&nbsp; 预计 " + html(estimate) + "</span>";
        const auto status = done ? "已完成" : value.isEmpty() ? "待指派" : "编写中";
        const auto color = done ? "#08815e" : value.isEmpty() ? "#9b5c14" : "#265bc8";
        return "<tr><td style='color:#617289'>" + role + "</td><td><b>" +
               (value.isEmpty() ? QString("未指派") : html(value)) + "</b>" + estimate +
               "</td><td align='right' style='color:" + color + "'>" + status + "</td></tr>";
    };
    const auto manager = r.businessManager();
    auto line =
        QString("<table width='100%' cellspacing='0' cellpadding='2'>"
                "<tr><td width='74' style='color:#617289'>业务经理</td><td colspan='2'><b>%1</b></td></tr>")
            .arg(manager.isEmpty() ? "—" : html(manager)) +
        person("电气", r.electric, r.eDone) + person("结构", r.mechanical, r.mDone);
    auto timeRow = [&](QString title, QString value, QString color) {
        if (!value.isEmpty())
            line += "<tr><td style='font-size:13px;color:" + color + "'>" + title +
                    "</td><td colspan='2' style='font-size:13px;color:" + color + "'>" + html(value) +
                    "</td></tr>";
    };
    timeRow("指南预计", r.field("指南预计用时"), "#617289");
    timeRow("开始时间", r.field("开始时间"), "#617289");
    timeRow(r.overdue() ? "已逾期" : "截止日期", r.due, r.overdue() ? "#b64429" : "#617289");
    timeRow("结构完成", r.field("结构完成时间"), "#08815e");
    timeRow("电气完成", r.field("电气完成时间"), "#08815e");
    line += "</table>";
    owners->setText(line);
    owners->setMinimumHeight(qMin(196, owners->heightForWidth(qMax(314, owners->width()))));
    owners->setToolTip(line);
    auto fields = r.demand;
    QString productionHtml;
    if (r.category() == ReviewType::Production) {
        for (const auto &title : Record::productionFields()) {
            productionHtml += detailRow(title, fields.value(title));
            fields.remove(title);
        }
    }
    demand->setHtml(
        "<p style='font-size:12px;color:#65768e'>" + html(date) + "</p>" +
        detailHtml({{"需求类型", r.requirement()}}, {}) + detailHtml(r.order, {}) + productionHtml +
        detailHtml(fields, productionHtml.isEmpty() ? "尚未获取需求，管理员可点击「更新评审」。" : ""));
    QString reviewHtml;
    auto compareField = [&](QString name, QString previous, QString current) {
        reviewHtml += detailHtml({{"变更前 · " + name, previous}}, {});
        reviewHtml += detailHtml({{"当前 · " + name, current}}, {});
    };
    if (r.initialChanged)
        compareField("订单组长初审", r.previousInitial, r.initialOpinion());
    if (r.commentChanged)
        compareField("二次修改注释", r.previousComment, r.revisionComment());
    for (const auto &name : Record::trackedRoles())
        if (r.previousRoles.contains(name))
            compareField(name, r.previousRoles.value(name).toString(), joinValue(r.opinions.value(name)));
    auto rest = r.opinions;
    for (auto name : {"已与研发确认信息内容", "行业特殊需求", "二次修改注释", "电气负责人意见"})
        if (rest.contains(name)) {
            reviewHtml += detailHtml({{name, rest.value(name)}}, {});
            rest.remove(name);
        }
    if (!rest.isEmpty() || reviewHtml.isEmpty())
        reviewHtml += detailHtml(rest, "尚无评审意见。");
    opinions->setHtml(reviewHtml);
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
    filter.apply(group->checkedId(), search->text(), currentOwner());
    pages->setCurrentIndex(model.items.isEmpty() ? 1 : filter.rowCount() == 0 ? 2 : 0);
    if (filter.rowCount() > 0 && table->selectionModel()->selectedRows().isEmpty())
        table->selectRow(0);
    showDetails();
}
void Window::updateRows(QList<Record> items, QString focus) {
    workspaceRows = items;
    if (!admin) {
        const auto owner = currentOwner();
        items.erase(
            std::remove_if(items.begin(), items.end(), [&](const Record &r) { return !r.assignedTo(owner); }),
            items.end());
        if (group->checkedId() == 1 || group->checkedId() == 4)
            group->button(0)->setChecked(true);
    }
    for (int id : {1, 4})
        group->button(id)->setVisible(admin);
    emptyTitle->setText(admin ? "暂无评审" : me.isEmpty() ? "请登录 OA" : "暂无负责的指南");
    emptyHint->setVisible(admin);
    QStringList wanted = focus.isEmpty() ? idsOf(selected()) : QStringList{focus};
    QSet<QString> keep(wanted.begin(), wanted.end());
    auto scroll = table->verticalScrollBar()->value();
    if (!focus.isEmpty()) {
        resetFilters();
    }
    if (!focus.isEmpty() || (!loaded && !items.isEmpty())) {
        auto type = focus.isEmpty() ? items.first().category() : reviewType(focus);
        if (!focus.isEmpty())
            for (const auto &r : std::as_const(items))
                if (r.id == focus) {
                    type = r.category();
                    break;
                }
        categories->button(int(type == ReviewType::Other ? ReviewType::All : type))->setChecked(true);
    }
    const auto type = ReviewType(categories->checkedId());
    QString groupKey = type == ReviewType::Production ? "production"
                       : type == ReviewType::All      ? "all"
                                                      : "orders";
    groupKey.prepend(admin ? "table/admin/" : "table/member/");
    const bool switchGroup = groupKey != columnGroup;
    if (switchGroup) {
        if (!columnGroup.isEmpty())
            cfg.setValue(columnGroup + "/header", table->horizontalHeader()->saveState());
        columnGroup = groupKey;
        auto saved = cfg.value(columnGroup + "/columns").toStringList();
        if (type == ReviewType::Production && !cfg.value(columnGroup + "/productionV5").toBool()) {
            auto oldDefaults = Record::columns().mid(0, 6);
            oldDefaults << "需求类型" << "生产订单号" << "序列号" << "评审信息" << "要求完成时间";
            if (saved.isEmpty() || saved == oldDefaults) {
                saved.clear();
                cfg.remove(columnGroup + "/columns");
                cfg.remove(columnGroup + "/header");
            }
            cfg.setValue(columnGroup + "/productionV5", true);
        }
        if (saved.isEmpty() && type != ReviewType::Production && !admin && !demo && cfg.contains("columns"))
            saved = cfg.value("columns").toStringList();
        const QStringList legacy{"評審單號", "客戶名稱", "指南進度", "電氣負責人", "結構負責人",
                                 "截止日期", "匯入日期", "流程 ID",  "最近擷取",   "備註"};
        if (saved.value(0) == legacy.first())
            for (auto &col : saved)
                if (auto i = legacy.indexOf(col); i >= 0)
                    col = Record::columns().at(i);
        cols = saved.value(0) == "评审单号" ? saved : defaultColumns();
        if (!admin)
            cols.erase(std::remove_if(cols.begin(), cols.end(),
                                      [](const QString &field) { return Access::financial(field); }),
                       cols.end());
    }
    QSignalBlocker blocked(table->selectionModel());
    model.replace(std::move(items), cols);
    if (switchGroup)
        setColumns(true);
    updatePeople();
    showTasks();
    updateCounts();
    filter.apply(group->checkedId(), search->text(), currentOwner());
    auto sm = table->selectionModel();
    sm->clear();
    for (int i = 0; i < filter.rowCount() && !keep.isEmpty(); ++i) {
        auto pos = filter.index(i, 0);
        if (!keep.remove(model.items.at(filter.mapToSource(pos).row()).id))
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
