#include "window.h"
#include "dialogs.h"

QWidget *Window::workPage(int index, const QString &title) {
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(23, 18, 23, 15);
    if (index == 0) {
        layout->addStretch();
        layout->addWidget(label(title, "title"), 0, Qt::AlignCenter);
        layout->addWidget(label("功能预留，暂未开放", "muted"), 0, Qt::AlignCenter);
        layout->addStretch();
        return page;
    }
    auto head = new QHBoxLayout;
    if (index == 3) {
        auto group = new QButtonGroup(page);
        for (auto name : {"订单改进", "模块化改进", "质量改进", "生产改进"}) {
            auto b = button(name, "", "category");
            b->setCheckable(true);
            group->addButton(b);
            head->addWidget(b);
        }
        group->buttons().first()->setChecked(true);
        connect(group, qOverload<QAbstractButton *>(&QButtonGroup::buttonClicked), page, [this](QAbstractButton *b) {
            improvement = b->text();
            showTasks();
        });
    } else
        head->addWidget(label(title, "heading"));
    head->addStretch();
    auto send = button("发送任务通知", "", "accent");
    adminControls << send;
    head->addWidget(send);
    auto add = button("新建任务", "plus", "primary");
    adminControls << add;
    head->addWidget(add);
    layout->addLayout(head);
    auto list = new QListWidget;
    taskLists[index] = list;
    connect(send, &QPushButton::clicked, this, [this, list] {
        if (!requireAdmin())
            return;
        auto row = list->currentItem();
        auto task = row ? row->data(Qt::UserRole).toJsonObject() : QJsonObject{};
        if (task.isEmpty()) {
            message("请先选择要通知的任务。");
            return;
        }
        Letter letter;
        letter.title = task["category"].toString() + " · 任务提醒";
        letter.body = task["title"].toString();
        letter.recipients = QStringList{task["owner"].toString()};
        compose(letter);
    });
    list->setWordWrap(true);
    list->setAlternatingRowColors(true);
    layout->addWidget(list);
    layout->addWidget(label("管理员可双击任务修改内容、负责人和完成状态。", "muted"));
    connect(add, &QPushButton::clicked, this,
            [this, index, title] { editTask(index == 3 ? improvement : title); });
    connect(list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *row) {
        const auto item = row->data(Qt::UserRole).toJsonObject();
        if (!item.isEmpty())
            editTask(item.value("category").toString(), item);
    });
    return page;
}
void Window::showTasks() {
    for (auto page : taskLists)
        page->clear();
    auto index = modules->currentIndex();
    auto list = taskLists.value(index);
    if (!list)
        return;
    const auto self = currentOwner();
    auto category = index == 3 ? improvement : QString("售后工作");
    const auto filter = selectedNames.value(index).trimmed();
    for (auto entry : tasks) {
        const auto item = entry.toObject();
        const auto owner = item.value("owner").toString();
        if (!admin && (self.isEmpty() || owner != self))
            continue;
        if (item.value("category") != category || (!filter.isEmpty() && owner != filter))
            continue;
        auto text =
            QString("%1    ·    %2    ·    %3")
                .arg(item.value("done").toBool() ? "已完成" : "进行中", owner, item.value("title").toString());
        auto row = new QListWidgetItem(text, list);
        row->setData(Qt::UserRole, item);
        row->setSizeHint(QSize(0, 48));
    }
    if (list->count() == 0) {
        auto row =
            new QListWidgetItem(!admin ? (self.isEmpty() ? "请登录 OA 查看本人任务。" : "暂无本人负责的任务。")
                                : filter.isEmpty() ? "暂无任务，点击右上角新建。"
                                                   : "没有符合该负责人的任务。",
                                list);
        row->setFlags(Qt::NoItemFlags);
        row->setTextAlignment(Qt::AlignCenter);
        row->setSizeHint(QSize(0, 100));
    }
}
void Window::editTask(QString category, QJsonObject item) {
    if (!ready() || !requireAdmin())
        return;
    QDialog d(this);
    d.setWindowTitle(category);
    d.resize(460, 200);
    auto form = new QFormLayout(&d);
    auto title = new QLineEdit(item.value("title").toString());
    title->setMaxLength(250);
    auto person = new QComboBox;
    person->setEditable(true);
    for (int i = 1; i < personFilter->count(); ++i)
        person->addItem(personFilter->itemText(i));
    person->setCurrentText(item.value("owner").toString(me));
    auto done = new QCheckBox("已完成");
    done->setChecked(item.value("done").toBool());
    form->addRow("任务内容", title);
    form->addRow("负责人", person);
    form->addRow("", done);
    auto save = button("保存", "", "primary");
    form->addRow("", save);
    connect(save, &QPushButton::clicked, &d, [&] {
        auto name = person->currentText().trimmed();
        if (name.isEmpty() || !personError(name).isEmpty() || title->text().trimmed().isEmpty()) {
            Dialogs::info(&d, category, "请填写任务内容和一位负责人。");
            return;
        }
        item["category"] = category;
        item["owner"] = name;
        item["title"] = title->text().trimmed();
        item["done"] = done->isChecked();
        d.accept();
    });
    if (d.exec() != QDialog::Accepted)
        return;
    run([this, item, path = dir] { store->saveTask(path, item); },
        [this](QString error) {
            if (!error.isEmpty())
                Dialogs::info(this, "任务保存失败", error);
            else
                personFilter->setCurrentIndex(0);
            reload(true);
        });
}
