#include "window.h"
#include "dialogs.h"

bool Window::requireAdmin() {
    if (!admin || !ready())
        return false;
    if (store->isAdmin(dir))
        return true;
    lockAdmin();
    return false;
}
bool Window::loginAdmin() {
    // Never probe an unavailable network path synchronously on the GUI thread.
    const bool recover = !admin && dir != local && unavailable;
    if (recover && scan.busy()) {
        scan.cancel();
        store = std::make_shared<Store>(store->fields);
    }
    if (!ready())
        return false;
    if (requireAdmin())
        return true;
    const auto path = recover ? local : dir;
    const auto prompt = recover ? "工作目录不可用。请输入本机管理员密码，切回本机工作区。" : "请输入管理员密码";
    bool ok = false;
    auto password = QInputDialog::getText(this, "管理员验证", prompt, QLineEdit::Password, {}, &ok);
    if (!ok || password.isEmpty())
        return false;
    // 身份变化后重新读取工作区，更新受保护字段。
    QEventLoop loop;
    Snapshot snapshot;
    QString error;
    message("正在验证管理员身份…");
    run(
        [this, &snapshot, path, password] {
            store->unlock(path, password);
            snapshot = store->scan(path, true);
        },
        [&](QString e) {
            error = e;
            loop.quit();
        });
    password.clear();
    loop.exec(QEventLoop::ExcludeUserInputEvents);
    if (!error.isEmpty() || !snapshot.administrator) {
        store->lock();
        message("管理员验证未通过。");
        Dialogs::info(this, "验证失败", error.isEmpty() ? "权限文件已发生变化，请重试。" : error);
        return false;
    }
    if (recover) {
        clearMailbox();
        dir = local;
        unavailable = false;
        cfg.setValue("path", dir);
        loaded = false;
        priorTasks.clear();
        search->clear();
        group->button(0)->setChecked(true);
    }
    admin = true;
    engineers = snapshot.engineers;
    tasks = snapshot.tasks;
    showTasks();
    updateRows(snapshot.items);
    loaded = true;
    status();
    message("管理员已登录，操作结束后请点击“退出管理”。");
    if (!snapshot.warnings.isEmpty())
        Dialogs::info(this, "部分记录无法读取", "请先检查工作区文件。", snapshot.warnings);
    return true;
}

void Window::adminSettings() {
    if (!requireAdmin())
        return;
    QDialog dialog(this);
    dialog.setWindowTitle("管理员设置");
    dialog.setMinimumWidth(440);
    auto layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 22, 24, 20);
    layout->setSpacing(12);
    auto heading = new QHBoxLayout;
    heading->addWidget(label("管理员设置", "heading"));
    heading->addStretch();
    heading->addWidget(label("已登录", "count"));
    layout->addLayout(heading);
    auto path = label(demo ? "示例工作区" : QDir::toNativeSeparators(dir), "muted");
    path->setToolTip(html(path->text()));
    path->setText(path->fontMetrics().elidedText(path->text(), Qt::ElideMiddle, 390));
    layout->addWidget(path);
    auto grid = new QGridLayout;
    grid->setSpacing(10);
    layout->addLayout(grid);
    std::function<void()> action;
    auto add = [&](int row, int col, QString title, QString icon, std::function<void()> fn,
                   bool enabled = true) {
        auto item = button(title, icon);
        item->setEnabled(enabled);
        if (row < 0)
            heading->addWidget(item);
        else
            grid->addWidget(item, row, col);
        connect(item, &QPushButton::clicked, &dialog, [&, fn] {
            action = fn;
            dialog.accept();
        });
    };
    add(0, 0, "工作区设置", "settings", [this] { configure(); }, !demo);
    add(
        0, 1, "打开工作目录", "folder",
        [this] {
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(dir)))
                message("无法打开工作目录，请检查网络和共享权限。");
        },
        !demo);
    add(1, 0, "导入产品部人员", "user", [this] { importPeople(); }, !demo);
    add(1, 1, "接口维护", "settings", [this] { maintain(); }, !demo);
    auto count = modules->currentIndex() == 1 ? selected().size() : 0;
    grid->addWidget(
        label(count ? QString("导出已选的 %1 条评审").arg(count) : "请先在指南工作中选择要导出的评审", "muted"),
        2, 0, 1, 2);
    add(3, 0, "导出完整 JSON", "export", [this] { exportSelected(false); }, count > 0);
    add(3, 1, "导出训练样本 JSONL", "export", [this] { exportSelected(true); }, count > 0);
    add(-1, 0, "退出管理", "", [this] { lockAdmin(); });
    add(-1, 1, "修改密码", "", [this] { changePassword(); });
    grid->addWidget(label("指南工作", "subtitle"), 5, 0, 1, 2);
    add(
        6, 0, "加载建单明细", "",
        [this] {
            navigation->button(1)->click();
            loadSheet(Sheet::Orders);
        },
        !demo);
    add(
        6, 1, "加载生产问题", "",
        [this] {
            navigation->button(1)->click();
            loadSheet(Sheet::Production);
        },
        !demo);
    add(
        7, 0, "更新评审", "refresh",
        [this] {
            navigation->button(1)->click();
            ensureLogin([this] { start({}, true); });
        },
        !demo && std::any_of(model.items.cbegin(), model.items.cend(),
                             [](const Record &r) { return batchReview(r.id); }));
    add(7, 1, "导入评审", "plus", [this] {
        navigation->button(1)->click();
        importReview();
    });
    add(8, 0, "工程师分类", "user", [this] { classify(engineers); }, !engineers.entries.isEmpty());
    add(8, 1, "发送站内通知", "", [this] { compose(); }, !demo);
    auto foot = new QHBoxLayout;
    foot->addWidget(label("AIOA  V" + qApp->applicationVersion() + "  ·  作者 wzl", "tiny"));
    foot->addStretch();
    auto close = button("返回工作台", "", "accent");
    close->setDefault(true);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    foot->addWidget(close);
    layout->addLayout(foot);
    if (dialog.exec() == QDialog::Accepted && action && requireAdmin())
        action();
}
void Window::importReview() {
    if (!requireAdmin())
        return;
    QDialog dialog(this);
    dialog.setWindowTitle("导入评审");
    auto layout = new QVBoxLayout(&dialog);
    auto online = button("从 OA 导入评审号", "", "primary");
    auto manual = button("手动添加与指派", "plus");
    auto file = button("导入 XLSX / JSON / JSONL", "folder");
    auto paste = button("从 Excel/WPS 粘贴", "copy");
    online->setEnabled(!demo);
    for (auto b : {online, manual, file, paste})
        layout->addWidget(b);
    connect(online, &QPushButton::clicked, &dialog, [&] { dialog.done(1); });
    connect(manual, &QPushButton::clicked, &dialog, [&] { dialog.done(2); });
    connect(file, &QPushButton::clicked, &dialog, [&] { dialog.done(3); });
    connect(paste, &QPushButton::clicked, &dialog, [&] { dialog.done(4); });
    switch (dialog.exec()) {
    case 1: {
        auto ids = Dialogs::numbers(this);
        if (!ids.isEmpty())
            ensureLogin([this, ids] { start(ids); });
        break;
    }
    case 2:
        editRecord(true);
        break;
    case 3:
        importFile();
        break;
    case 4:
        pasteSheet();
        break;
    }
}
void Window::lockAdmin() {
    if (!admin)
        return;
    store->lock();
    admin = false;
    auto items = workspaceRows;
    for (auto &r : items) {
        for (auto obj : {&r.order, &r.demand, &r.opinions})
            for (const auto &k : obj->keys())
                if (Access::financial(k))
                    obj->remove(k);
    }
    resetFilters();
    categories->button(int(ReviewType::All))->setChecked(true);
    updateRows(items);
    status();
    message("已退出管理，金额已隐藏。");
}
void Window::changePassword() {
    if (!ready() || !requireAdmin())
        return;
    QDialog dialog(this);
    dialog.setWindowTitle("修改管理员密码");
    auto form = new QFormLayout(&dialog);
    auto password = [&](const QString &title) {
        auto edit = new QLineEdit;
        edit->setEchoMode(QLineEdit::Password);
        edit->setMaxLength(128);
        edit->setMinimumWidth(245);
        form->addRow(title, edit);
        return edit;
    };
    auto old = password("当前密码"), next = password("新密码"), again = password("确认新密码");
    form->addRow(label("更改对整个工作区生效。请妥善保管密码和权限文件。", "muted"));
    auto save = button("保存新密码", "", "primary");
    form->addRow("", save);
    connect(save, &QPushButton::clicked, &dialog, [&] {
        if (again->text() != next->text()) {
            Dialogs::info(&dialog, "密码不一致", "请重新确认新密码。");
            return;
        }
        dialog.accept();
    });
    if (dialog.exec() != QDialog::Accepted)
        return;
    run([this, path = dir, prior = old->text(),
         value = next->text()] { store->changePassword(path, prior, value); },
        [this](QString error) {
            if (error.isEmpty()) {
                lockAdmin();
                message("管理员密码已更新，请使用新密码登录。");
            } else
                Dialogs::info(this, "修改失败", error);
        });
}
void Window::editNote() {
    if (!ready())
        return;
    auto rows = selected();
    if (rows.size() != 1)
        return;
    auto r = rows.first();
    QDialog d(this);
    d.setWindowTitle("编辑备注");
    auto form = new QVBoxLayout(&d);
    form->addWidget(label(r.reviewNumber().isEmpty() ? "未提供评审单号" : r.reviewNumber(), "subtitle"));
    auto edit = new QPlainTextEdit(r.note);
    edit->setPlaceholderText("填写协作信息、进度或交接说明，最多 8000 字");
    edit->setMinimumSize(420, 180);
    form->addWidget(edit);
    auto save = button("保存备注", "", "primary");
    form->addWidget(save, 0, Qt::AlignRight);
    connect(save, &QPushButton::clicked, &d, &QDialog::accept);
    if (d.exec() != QDialog::Accepted)
        return;
    const auto text = edit->toPlainText().trimmed();
    if (text == r.note)
        return;
    run([this, path = dir, r, text,
         actor = me] { store->saveNote(path, r, text, actor.isEmpty() ? "本机成员" : actor); },
        [this, text](QString e) {
            if (!e.isEmpty())
                Dialogs::info(this, "备注未保存", e + " 可从详细信息复制草稿。", {text});
            else
                message("备注已保存。");
            reload();
        });
}
