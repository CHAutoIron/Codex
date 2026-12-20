#include "window.h"
#include "dialogs.h"

namespace {
void styleList(QListWidget *list) {
    list->setStyleSheet("QListWidget{background:white;border:1px solid #d5dfeb;border-radius:7px;"
                        "alternate-background-color:#f7f9fd;outline:none;}"
                        "QListWidget::item{padding:6px 10px;}"
                        "QListWidget::item:selected{background:#eaf1ff;color:#1849b8;}");
}
} // namespace

void Window::notifyOwners(bool reminder) {
    if (demo || !requireAdmin())
        return;
    auto rows = selected();
    if (rows.size() != 1 || (reminder && !rows.first().hasChanges()))
        return;
    const auto record = rows.first();
    const auto pending = GuideNotice::pending(record, reminder);
    if (pending.isEmpty()) {
        Dialogs::info(this, "尚未指定负责人", "请先编辑分工，再提醒负责人。");
        return;
    }
    Letter draft;
    draft.title = pending.first().title();
    QStringList roles;
    for (const auto &notice : pending) {
        draft.recipients << notice.person;
        roles << notice.roles;
    }
    auto combined = pending.first();
    combined.roles = ownersOf(roles.join("、")).join("、");
    draft.body = combined.content();
    compose(draft, record, reminder);
}

void Window::compose(Letter draft, Record task, bool reminder) {
    if (demo || !requireAdmin())
        return;
    const bool general = draft.recipients.isEmpty();
    auto recipients = general ? engineers.names() : draft.recipients;
    if (recipients.isEmpty()) {
        Dialogs::info(this, "暂无收件人", "请在管理员设置中导入产品部人员。");
        return;
    }
    QDialog d(this);
    d.setWindowTitle("发送站内通知");
    d.setMinimumWidth(480);
    auto layout = new QVBoxLayout(&d);
    layout->setContentsMargins(22, 18, 22, 18);
    layout->setSpacing(9);
    auto head = new QHBoxLayout;
    head->addWidget(label("发送站内通知", "heading"));
    head->addStretch();
    auto all = new QCheckBox("全选", &d);
    if (general)
        head->addWidget(all);
    else
        all->hide();
    layout->addLayout(head);
    auto path = label(dir == local ? "当前为本机目录，其他电脑无法收信。请先选择共享工作目录。"
                                   : "消息保存至当前工作目录，收件人上线后可查看。",
                      dir == local ? "warning" : "muted");
    path->setWordWrap(true);
    path->setToolTip(html(QDir::toNativeSeparators(dir)));
    layout->addWidget(path);
    layout->addWidget(label(reminder ? "收件人 · 升级提醒将发送给全部负责人" : "收件人", "subtitle"));
    auto list = new QListWidget;
    styleList(list);
    list->setObjectName("recipients");
    list->setFixedHeight(qBound(56, int(recipients.size()) * 35 + 8, 165));
    for (const auto &name : std::as_const(recipients)) {
        QStringList roles;
        if (ownersOf(task.electric).contains(name))
            roles << "电气";
        if (ownersOf(task.mechanical).contains(name))
            roles << "结构";
        auto row = new QListWidgetItem(roles.isEmpty() ? name : name + "   ·   " + roles.join("、"), list);
        row->setCheckState(general ? Qt::Unchecked : Qt::Checked);
        if (reminder)
            row->setFlags(row->flags() & ~Qt::ItemIsUserCheckable);
    }
    connect(all, &QCheckBox::toggled, &d, [list](bool checked) {
        for (int i = 0; i < list->count(); ++i)
            list->item(i)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    });
    layout->addWidget(list);
    auto title = new QLineEdit;
    title->setObjectName("noticeTitle");
    title->setMaxLength(120);
    title->setPlaceholderText("通知标题");
    title->setText(draft.title);
    layout->addWidget(title);
    auto body = new QPlainTextEdit;
    body->setObjectName("noticeText");
    body->setPlainText(draft.body);
    body->setPlaceholderText("填写任务要求、完成时间或其他说明");
    body->setMinimumHeight(92);
    body->setMaximumHeight(165);
    layout->addWidget(body);
    auto actions = new QHBoxLayout;
    auto cancel = button("取消");
    auto send = button("确认发送", "", "primary");
    send->setAutoDefault(false);
    actions->addStretch();
    actions->addWidget(cancel);
    actions->addWidget(send);
    layout->addLayout(actions);
    connect(cancel, &QPushButton::clicked, &d, &QDialog::reject);
    connect(send, &QPushButton::clicked, &d, [&] {
        draft.recipients.clear();
        for (int i = 0; i < list->count(); ++i)
            if (reminder || list->item(i)->checkState() == Qt::Checked)
                draft.recipients << recipients.at(i);
        draft.title = title->text().trimmed();
        draft.body = body->toPlainText().trimmed();
        if (draft.recipients.isEmpty() || draft.title.isEmpty() || draft.body.isEmpty() ||
            draft.body.size() > 4000) {
            Dialogs::info(&d, "请检查通知", "请选择收件人并填写标题和正文，正文最多 4000 字。");
            return;
        }
        d.accept();
    });
    if (d.exec() != QDialog::Accepted || !requireAdmin())
        return;
    message("正在写入站内通知…");
    run([this, path = dir, draft, task, roster = engineers,
         sender = me] { store->post(path, draft, roster, sender, task); },
        [this, draft, task, reminder](QString error) {
            if (!error.isEmpty()) {
                message(error);
                Dialogs::info(this, "通知未发送", error, {draft.title, draft.body});
                reload(true);
                return;
            }
            message(QString("已发送站内通知，共 %1 位收件人。").arg(draft.recipients.size()));
            checkMailbox(true);
            if (reminder)
                resolveChange(task, WriteMode::ReminderSent);
        });
}

void Window::clearMailbox() {
    if (mailRead.busy()) {
        mailRead.cancel();
        mailbox = std::make_shared<Mailbox>();
    }
    pollAgain = false;
    inbox.clear();
    announced.clear();
    trayMail = false;
    displayUnread();
}

void Window::displayUnread() {
    int unread = 0;
    for (const auto &letter : std::as_const(inbox))
        if (!letter.read)
            ++unread;
    mailButton->setText(unread ? QString("消息  %1").arg(unread) : "消息");
    mailButton->setStyleSheet(unread ? "QPushButton{background:#fff0d6;color:#984600;border-color:#f5c17f;}"
                                     : "");
    mailButton->setToolTip(QString("站内消息 · %1 条未读").arg(unread));
    if (!unread)
        trayMail = false;
}

void Window::checkMailbox(bool force) {
    if (demo || closing || userId.isEmpty() || me.isEmpty())
        return;
    if (mailRead.busy()) {
        pollAgain |= force;
        return;
    }
    const auto path = dir, uid = userId, owner = currentOwner();
    auto letters = std::make_shared<QList<Letter>>();
    mailRead.start(
        [box = mailbox, path, uid, owner, force, letters] { *letters = box->receive(path, uid, owner, force); },
        [this, path, uid, owner, letters](QString error) {
            if (std::exchange(pollAgain, false)) {
                checkMailbox(true);
                return;
            }
            if (dir != path || userId != uid || owner != currentOwner()) {
                checkMailbox(true);
                return;
            }
            if (!error.isEmpty()) {
                mailButton->setToolTip(error);
                message("站内消息同步失败，恢复连接后自动重试。");
                return;
            }
            inbox = *letters;
            displayUnread();
            int fresh = 0;
            for (const auto &item : std::as_const(inbox))
                if (!item.read && !announced.contains(item.id)) {
                    announced.insert(item.id);
                    ++fresh;
                }
            if (fresh) {
                trayMail = true;
                const auto summary = QString("收到 %1 条站内通知，点击“消息”查看。").arg(fresh);
                message(summary);
                QApplication::alert(this);
                if (tray)
                    tray->showMessage("AIOA · 站内通知", summary);
            }
        });
}

void Window::openInbox() {
    if (demo || (!admin && userId.isEmpty()) || !ready())
        return;
    if (QApplication::activeModalWidget())
        return;
    checkMailbox();
    QList<Letter> letters;
    QDialog d(this);
    d.setWindowTitle("站内消息");
    d.resize(670, 480);
    auto layout = new QVBoxLayout(&d);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(10);
    auto header = new QHBoxLayout;
    header->addWidget(label("站内消息", "heading"));
    header->addStretch();
    bool write = false;
    if (admin) {
        auto send = button("发送站内通知", "", "primary");
        header->addWidget(send);
        connect(send, &QPushButton::clicked, &d, [&] {
            write = true;
            d.accept();
        });
    }
    layout->addLayout(header);
    auto list = new QListWidget;
    list->setAlternatingRowColors(true);
    list->setObjectName("messageList");
    styleList(list);
    layout->addWidget(list, 1);
    auto detail = new QPlainTextEdit;
    detail->setObjectName("messageContents");
    detail->setReadOnly(true);
    detail->setPlaceholderText(userId.isEmpty() ? "登录 OA 后查看个人收件箱。" : "暂无站内消息");
    layout->addWidget(detail, 1);
    auto actions = new QHBoxLayout;
    auto read = button("标为已读", "", "accent"), all = button("全部已读"), close = button("关闭");
    auto jump = button("查看指南", "", "accent");
    actions->addWidget(read);
    actions->addWidget(all);
    actions->addWidget(jump);
    actions->addStretch();
    actions->addWidget(close);
    layout->addLayout(actions);
    read->setEnabled(false);
    jump->hide();
    all->setEnabled(false);
    connect(list, &QListWidget::currentRowChanged, &d, [&](int i) {
        if (i < 0 || i >= letters.size())
            return;
        const auto &l = letters.at(i);
        detail->setPlainText(l.title + "\n" + l.sender + "  ·  " + localTime(l.at) + "\n\n" + l.body);
        read->setEnabled(!l.read);
        jump->setVisible(!l.review.isEmpty() && std::any_of(model.items.begin(), model.items.end(),
                                                            [&](const Record &r) { return r.id == l.review; }));
    });
    // The inbox can stay open across several background polls. Keep the selected message in view.
    auto refresh = [&] {
        if (letters.constData() == inbox.constData())
            return;
        const auto prior = letters.value(list->currentRow()).id;
        letters = inbox;
        list->clear();
        detail->clear();
        read->setEnabled(false);
        jump->hide();
        int current = 0;
        for (const auto &letter : std::as_const(letters)) {
            if (letter.id == prior)
                current = list->count();
            auto row = new QListWidgetItem(
                (letter.read ? "已读    " : "未读    ") + localTime(letter.at) + "    " + letter.title, list);
            if (!letter.read)
                row->setForeground(QColor("#2353cc"));
        }
        all->setEnabled(std::any_of(letters.cbegin(), letters.cend(), [](const Letter &l) { return !l.read; }));
        list->setCurrentRow(current);
    };
    refresh();
    QTimer monitor;
    connect(&monitor, &QTimer::timeout, &d, refresh);
    monitor.start(500);
    QStringList ids;
    QString focus;
    connect(close, &QPushButton::clicked, &d, &QDialog::reject);
    connect(read, &QPushButton::clicked, &d, [&] {
        ids << letters.at(list->currentRow()).id;
        d.accept();
    });
    connect(all, &QPushButton::clicked, &d, [&] {
        for (const auto &l : letters)
            if (!l.read)
                ids << l.id;
        d.accept();
    });
    connect(jump, &QPushButton::clicked, &d, [&] {
        const auto &l = letters.at(list->currentRow());
        if (!l.read)
            ids << l.id;
        focus = l.review;
        d.accept();
    });
    if (d.exec() != QDialog::Accepted)
        return;
    if (write) {
        compose();
        return;
    }
    if (!focus.isEmpty()) {
        navigation->button(1)->click();
        updateRows(workspaceRows, focus);
    }
    if (ids.isEmpty())
        return;
    run([path = dir, uid = userId, ids] { Mailbox::markRead(path, uid, ids); },
        [this, ids](QString err) {
            if (!err.isEmpty()) {
                Dialogs::info(this, "已读状态未保存", err);
                return;
            }
            for (auto &l : inbox)
                if (ids.contains(l.id))
                    l.read = true;
            displayUnread();
            checkMailbox();
        });
}
