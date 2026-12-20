#include "window.h"
#include "dialogs.h"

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
    nav->setContentsMargins(22, 7, 22, 7);
    nav->setSpacing(6);
    auto logo = new QLabel;
    logo->setPixmap(brand().pixmap(35, 35));
    nav->addWidget(logo);
    nav->addWidget(label("AIOA", "brand"));
    nav->addSpacing(6);
    const QStringList titles{"售前需求", "指南工作", "售后工作", "优化工作"};
    for (int i = 0; i < titles.size(); ++i) {
        auto tab = button(titles[i], "", "module");
        tab->setCheckable(true);
        navigation->addButton(tab, i);
        nav->addWidget(tab);
        modules->addWidget(i == 1 ? reviewPage() : workPage(i, titles[i]));
    }
    navigation->button(1)->setChecked(true);
    modules->setCurrentIndex(1);
    connect(navigation, &QButtonGroup::idClicked, modules, &QStackedWidget::setCurrentIndex);
    nav->addStretch();
    if (demo)
        nav->addWidget(label("示例模式", "warning"));
    mailButton->setObjectName("inboxButton");
    connect(mailButton, &QPushButton::clicked, this, &Window::openInbox);
    nav->addWidget(mailButton);
    nav->addWidget(notice);
    nav->addWidget(auth);
    avatar->setFixedSize(36, 36);
    avatar->setAlignment(Qt::AlignCenter);
    avatar->setStyleSheet(
        "background:#e2edff;color:#2153ca;border-radius:18px;font-weight:600;font-size:13px;");
    nav->addWidget(avatar);
    nav->addSpacing(6);
    nav->addWidget(identity);
    outer->addWidget(top);
    auto bar = new QHBoxLayout(peopleBar);
    bar->setContentsMargins(0, 0, 0, 0);
    bar->setSpacing(9);
    bar->addWidget(ownerLabel);
    personFilter->setObjectName("personFilter");
    personFilter->setPlaceholderText("全部负责人");
    personFilter->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    personFilter->setMinimumWidth(150);
    bar->addWidget(personFilter, 1);
    business->setObjectName("businessSearch");
    business->setPlaceholderText("业务经理");
    business->setToolTip("按业务经理或评审申请人搜索");
    business->setClearButtonEnabled(true);
    business->setMinimumWidth(108);
    connect(business, &QLineEdit::textChanged, this, [this](QString name) {
        filter.businessQuery = name.trimmed();
        updateCounts();
        filterNow();
    });
    auto others = new QHBoxLayout(otherFilters);
    others->setContentsMargins(23, 12, 23, 0);
    others->addStretch();
    otherFilters->hide();
    outer->addWidget(otherFilters);
    outer->addWidget(modules, 1);
    connect(modules, &QStackedWidget::currentChanged, this, [this, others](int index) {
        if (index == 1)
            ownerSlot->addWidget(peopleBar, 1);
        else
            others->addWidget(peopleBar);
        peopleBar->setVisible(admin);
        otherFilters->setVisible(admin && index != 1);
        personFilter->setCurrentIndex(qMax(0, personFilter->findText(selectedNames.value(index))));
        showTasks();
    });
    connect(personFilter, &QComboBox::currentIndexChanged, this, [this](int row) {
        const QString s = row > 0 ? personFilter->itemText(row) : QString();
        int index = modules->currentIndex();
        selectedNames[index] = s;
        if (index == 1) {
            filter.person = s.trimmed();
            updateCounts();
            filterNow();
        } else
            showTasks();
    });
    connect(auth, &QPushButton::clicked, this, [this] {
        if (!ready())
            return;
        if (oa.online()) {
            lockAdmin();
            oa.logout();
            updateIdentity();
            cfg.remove("oa/automatic");
            status();
            message("已清除本次 OA 会话。");
        } else
            login({}, true);
    });
    connect(identity, &QPushButton::clicked, this, [this] {
        if (admin)
            adminSettings();
        else
            loginAdmin();
    });
    auth->setEnabled(!demo);
    auto bottom = new QHBoxLayout;
    feedback->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    bottom->addWidget(feedback, 1);
    bottom->addWidget(cancel);
    cancel->hide();
    auto rescan = button("刷新", "refresh", "flat");
    rescan->setToolTip("重新读取工作区  F5");
    bottom->addWidget(rescan);
    bottom->setContentsMargins(23, 0, 23, 10);
    outer->addLayout(bottom);
    connect(cancel, &QPushButton::clicked, this, [this] {
        stopping = true;
        if (downloading) {
            downloading->setProperty("userCancelled", true);
            downloading->abort();
        }
        oa.cancel();
        status();
    });
    connect(rescan, &QPushButton::clicked, this, [this] {
        if (ready())
            reload(true);
    });
}

void Window::addCategories(QHBoxLayout *row) {
    auto add = [this, row](ReviewType type, const QString &title, const QString &hint) {
        auto tab = button(title, "", "category");
        tab->setProperty("title", title);
        tab->setToolTip(hint);
        tab->setCheckable(true);
        categories->addButton(tab, int(type));
        row->addWidget(tab);
    };
    add(ReviewType::New, "指南编写", "评审号以 8A、8P、PD、MG- 开头");
    add(ReviewType::Upgrade, "指南升级", "评审号以 MGSJ 开头");
    add(ReviewType::Production, "生产问题升级", "工艺要求升级的指南");
    add(ReviewType::All, "所有指南", "包括其他前缀的历史评审");
    add(ReviewType::Changed, "评审变更", "订单组长初审或二次修改注释已变更");
    categories->button(int(ReviewType::New))->setChecked(true);
    connect(categories, &QButtonGroup::idClicked, this, [this](int id) {
        if (id == int(ReviewType::Changed)) {
            resetFilters();
        }
        updateRows(workspaceRows);
    });
}

void Window::updateCounts() {
    filter.me = currentOwner();
    filter.type = ReviewType(categories->checkedId());
    QMap<ReviewType, int> counts;
    QList<int> states(views().size(), 0);
    for (const auto &record : std::as_const(model.items)) {
        if (record.hasChanges())
            ++counts[ReviewType::Changed];
        if (!filter.matchesPerson(record))
            continue;
        ++counts[ReviewType::All];
        ++counts[record.category()];
        if (!filter.matchesType(record))
            continue;
        for (int i = 0; i < states.size(); ++i)
            if (filter.matchesState(record, i))
                ++states[i];
    }
    for (auto tab : categories->buttons()) {
        const auto type = ReviewType(categories->id(tab));
        auto n = counts.value(type);
        if (type == ReviewType::Changed)
            tab->setStyleSheet(n ? "QPushButton{background:#fff1ce;color:#8b4805;border-color:#f1c46a;} "
                                   "QPushButton:checked{background:#99500a;color:white;}"
                                 : "");
        tab->setText(tab->property("title").toString() + "  " + QString::number(n));
    }
    const auto names = views();
    for (int i = 0; i < names.size(); ++i)
        group->button(i)->setText(names[i] + "  " + QString::number(states[i]));
}

void Window::resetFilters() {
    filter.kind.clear();
    kindFilter->setText("类型 · 全部");
    business->clear();
    search->clear();
    if (modules->currentIndex() == 1)
        personFilter->setCurrentIndex(0);
    group->button(0)->setChecked(true);
}
void Window::openMyTasks() {
    navigation->button(1)->click();
    resetFilters();
    categories->button(int(ReviewType::All))->click();
    if (admin)
        group->button(4)->click();
}
