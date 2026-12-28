#include "window.h"
#include "dialogs.h"
#include "endpoints.h"
#include "reviewbrowser.h"

void Window::updatePeople() {
    QSignalBlocker guard(personFilter);
    const auto names = engineers.names();
    for (auto &name : selectedNames)
        if (!names.contains(name) || !admin)
            name.clear();
    filter.person = selectedNames.value(1);
    personFilter->clear();
    personFilter->addItem("全部负责人");
    if (admin)
        personFilter->addItems(names);
    personFilter->setCurrentIndex(
        qMax(0, personFilter->findText(selectedNames.value(modules->currentIndex()))));
    peopleBar->setVisible(admin);
    otherFilters->setVisible(admin && modules->currentIndex() != 1);
    personFilter->setVisible(admin);
    ownerLabel->setVisible(admin);
}

void Window::updateIdentity(QString name, QString id) {
    clearMailbox();
    me = name;
    userId = id;
    priorTasks.clear();
    if (!admin) {
        resetFilters();
        categories->button(int(ReviewType::All))->setChecked(true);
    }
    updateRows(workspaceRows);
    if (!me.isEmpty()) {
        alert(model.items);
        checkMailbox(true);
    }
}
void Window::importPeople() {
    if (demo || !requireAdmin())
        return;
    ensureLogin([this] {
        message("正在读取产品部人员…");
        oa.department([this](OaClient::People people, QString error) {
            status();
            if (!error.isEmpty() || people.isEmpty()) {
                Dialogs::info(this, "人员导入", error.isEmpty() ? "未找到产品部成员，原名单已保留。" : error);
                message("人员名单未更改。");
                return;
            }
            try {
                classify(engineers.withDepartment(people));
            } catch (const QString &reason) {
                Dialogs::info(this, "人员导入", reason);
            }
        });
        status();
    });
}

void Window::addMember() {
    if (demo || !requireAdmin())
        return;
    const auto prior = engineers;
    QDialog dialog(this);
    dialog.setWindowTitle("手动添加成员");
    dialog.setMinimumWidth(440);
    auto layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(22, 20, 22, 20);
    layout->setSpacing(14);
    layout->addWidget(label("手动添加成员", "heading"));
    auto form = new QFormLayout;
    auto name = new QLineEdit;
    name->setObjectName("memberName");
    name->setPlaceholderText("填写与登录 OA 一致的姓名");
    auto id = new QLineEdit;
    id->setObjectName("memberId");
    id->setPlaceholderText("选填，建议绑定以识别收件人");
    auto role = new QComboBox;
    role->setObjectName("memberRole");
    role->addItem("结构工程师", "结构");
    role->addItem("电气工程师", "电气");
    form->addRow("姓名", name);
    form->addRow("OA 编号", id);
    form->addRow("专业", role);
    layout->addLayout(form);
    auto hint = label(
        "成员将保存到共享名单。未绑定编号时，按完整姓名匹配分工和站内消息。重名人员请从 OA 导入。", "muted");
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto actions = new QHBoxLayout;
    auto cancel = button("取消"), save = button("添加成员", "", "primary");
    save->setDefault(true);
    actions->addStretch();
    actions->addWidget(cancel);
    actions->addWidget(save);
    layout->addLayout(actions);
    Engineers next = prior;
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(save, &QPushButton::clicked, &dialog, [&] {
        try {
            next.addManual(name->text(), role->currentData().toString(), id->text());
            dialog.accept();
        } catch (const QString &error) {
            Dialogs::info(&dialog, "无法添加成员", error);
        }
    });
    if (dialog.exec() == QDialog::Accepted)
        saveRoster(prior, next);
}

void Window::classify(Engineers next) {
    if (!requireAdmin())
        return;
    QDialog dialog(this);
    const auto prior = engineers;
    dialog.setWindowTitle("产品部工程师分类");
    dialog.resize(500, 500);
    auto layout = new QVBoxLayout(&dialog);
    layout->addWidget(label(QString("产品部人员  ·  %1 人").arg(next.entries.size()), "heading"));
    auto hint = label(
        "保存后共享名单将与表内人员一致。手动成员可补填 OA 编号。未分类人员不能指派为指南负责人。", "muted");
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto table = new QTableWidget(next.entries.size(), 3);
    table->setHorizontalHeaderLabels({"姓名", "OA 编号", "工程师专业"});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(43);
    const auto ids = next.entries.keys();
    for (int i = 0; i < ids.size(); ++i) {
        const auto row = next.entries.value(ids[i]).toObject();
        table->setItem(i, 0, new QTableWidgetItem(row.value("name").toString()));
        if (Engineers::localId(ids[i])) {
            auto editor = new QLineEdit;
            editor->setPlaceholderText("手动 · 可补填");
            table->setCellWidget(i, 1, editor);
        } else
            table->setItem(i, 1, new QTableWidgetItem(ids[i]));
        auto role = new QComboBox;
        role->addItem("未分类", "");
        role->addItem("结构工程师", "结构");
        role->addItem("电气工程师", "电气");
        role->setCurrentIndex(qMax(0, role->findData(row.value("role").toString())));
        table->setCellWidget(i, 2, role);
    }
    layout->addWidget(table);
    auto save = button("保存分类", "", "primary");
    layout->addWidget(save, 0, Qt::AlignRight);
    connect(save, &QPushButton::clicked, &dialog, [&] {
        Engineers draft = next;
        for (int i = 0; i < ids.size(); ++i) {
            auto original = ids[i];
            auto row = next.entries.value(original).toObject();
            row["role"] = qobject_cast<QComboBox *>(table->cellWidget(i, 2))->currentData().toString();
            auto key = original;
            if (auto editor = qobject_cast<QLineEdit *>(table->cellWidget(i, 1))) {
                auto bound = editor->text().trimmed();
                if (!bound.isEmpty()) {
                    if (!numericId(bound) || bound.startsWith('0') || draft.entries.contains(bound)) {
                        Dialogs::info(&dialog, "编号无效", "请填写未使用的正整数 OA 编号。");
                        return;
                    }
                    draft.entries.remove(original);
                    key = bound;
                }
            }
            draft.entries[key] = row;
        }
        next = draft;
        dialog.accept();
    });
    if (dialog.exec() == QDialog::Accepted)
        saveRoster(prior, next);
    else
        message("人员名单未更改。");
}
void Window::saveRoster(const Engineers &prior, const Engineers &next) {
    if (!requireAdmin())
        return;
    run([this, prior, next, path = dir] { store->saveEngineers(path, prior, next); },
        [this, next](QString error) {
            if (!error.isEmpty()) {
                Dialogs::info(this, "未保存分类", error);
                return;
            }
            engineers = next;
            updateRows(workspaceRows);
            message(QString("共享名单已更新，共 %1 人。").arg(next.entries.size()));
        });
}

void Window::maintain() {
    QDialog dialog(this);
    dialog.setWindowTitle("接口维护");
    dialog.resize(650, 570);
    auto layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(22, 18, 22, 18);
    layout->setSpacing(12);
    layout->addWidget(label("OA 站点", "heading"));
    auto site = new QLineEdit(Endpoints::site());
    site->setObjectName("oaSite");
    site->setPlaceholderText("https://oa.example.com");
    auto form = new QFormLayout;
    form->addRow("OA 根地址", site);
    layout->addLayout(form);
    layout->addWidget(label("OA 接口路径", "subtitle"));
    auto area = new QScrollArea;
    auto content = new QWidget;
    auto paths = new QFormLayout(content);
    area->setWidget(content);
    area->setWidgetResizable(true);
    layout->addWidget(area, 1);
    QMap<QString, QLineEdit *> inputs;
    for (const auto &route : Endpoints::routes()) {
        auto edit = new QLineEdit(Endpoints::path(route.key));
        edit->setObjectName("route_" + route.key);
        inputs[route.key] = edit;
        paths->addRow(route.title, edit);
    }
    auto reset = button("恢复默认路径");
    paths->addRow("", reset);
    connect(reset, &QPushButton::clicked, &dialog, [inputs] {
        for (const auto &item : Endpoints::routes())
            inputs[item.key]->setText(item.path);
    });
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto origin = OaClient::originFor(site->text());
        if (origin.isEmpty() && !site->text().trimmed().isEmpty()) {
            Dialogs::info(&dialog, "地址无效", "请填写 OA 根地址，不要包含查询参数。");
            return;
        }
        for (const auto &route : Endpoints::routes()) {
            auto s = inputs[route.key]->text().trimmed();
            if (!Endpoints::validPath(s)) {
                Dialogs::info(&dialog, "接口路径无效", route.title + " 应为同站路径。");
                return;
            }
        }
        bool changed = origin != Endpoints::site();
        if (changed) {
            cfg.remove("oa/automatic");
            cfg.remove("oa/user");
        }
        cfg.setValue("oa/site", origin);
        for (auto it = inputs.begin(); it != inputs.end(); ++it) {
            auto s = it.value()->text().trimmed();
            changed |= s != Endpoints::path(it.key());
            cfg.setValue("routes/" + it.key(), s);
        }
        if (changed) {
            cfg.remove("oa/automatic");
            oa.logout();
            updateIdentity();
            status();
        }
        dialog.accept();
    });
    dialog.exec();
}

void Window::openReview() {
    const auto rows = selected();
    if (demo || !ready() || rows.size() != 1)
        return;
    const auto &r = rows.first();
    const auto mark = r.reviewNumber();
    if (mark.isEmpty())
        return;
    ensureLogin([this, mark, id = r.requestId] {
        message("正在核对评审号与 OA 会话…");
        // Validate identity and authorization without writing the shared record.
        oa.fetch(id.isEmpty() ? mark : id, [this, mark](QJsonObject obj, QString rid, QString error) {
            status();
            if (error.isEmpty()) {
                try {
                    store->fields.parse(obj, rid, mark);
                } catch (const QString &e) {
                    error = e;
                }
            }
            if (!error.isEmpty()) {
                message(error);
                return;
            }
            const auto page = oa.reviewPage(rid);
            if (!page.url.isValid() || page.cookies.isEmpty()) {
                message("未取得评审网页地址或有效的 OA 会话，请检查接口设置并重新登录。");
                return;
            }
            message("已核对评审 " + mark);
            showReviewBrowser(this, mark, page);
        });
        status();
    });
}
void Window::openFile() {
    if (!ready() || demo)
        return;
    auto rows = selected();
    int index = files->currentRow();
    if (rows.size() != 1 || index < 0 || index >= rows.first().attachments.size())
        return;
    auto r = rows.first();
    auto file = r.attachments.at(index);
    ensureLogin([this, file, r] {
        message("正在获取最新附件授权…");
        oa.fetch(r.requestId.isEmpty() ? r.reviewNumber() : r.requestId,
                 [this, file, r](QJsonObject obj, QString id, QString error) {
                     status();
                     if (error.isEmpty()) {
                         try {
                             store->fields.parse(obj, id, r.reviewNumber());
                         } catch (const QString &e) {
                             error = e;
                         }
                     }
                     if (!error.isEmpty()) {
                         message(error);
                         return;
                     }
                     auto link = Attachment::downloadLink(obj, file);
                     message("正在下载附件…");
                     oa.attachment(link, [this, file](QByteArray data, QString e) {
                         status();
                         if (!e.isEmpty()) {
                             message(e);
                             Dialogs::info(this, "无法打开附件", e);
                             return;
                         }
                         message("已获取附件。");
                         showFile(file.name, data);
                     });
                     status();
                 });
        status();
    });
}
void Window::showFile(QString name, QByteArray data) {
    name = QFileInfo(name.replace('\\', '/')).fileName();
    QDialog dialog(this);
    dialog.setWindowTitle("查看附件");
    auto layout = new QVBoxLayout(&dialog);
    layout->addWidget(label(name, "subtitle"));
    QBuffer buf(&data);
    buf.open(QIODevice::ReadOnly);
    QImageReader reader(&buf);
    reader.setAutoTransform(true);
    auto size = reader.size();
    QImage image;
    if (size.isValid() && qint64(size.width()) * size.height() <= 40000000)
        image = reader.read();
    if (!image.isNull()) {
        auto preview = new QLabel;
        auto bounds = screen()->availableGeometry().size() * 0.75;
        preview->setPixmap(QPixmap::fromImage(image).scaled(image.size().boundedTo(bounds), Qt::KeepAspectRatio,
                                                            Qt::SmoothTransformation));
        layout->addWidget(preview, 0, Qt::AlignCenter);
    } else
        layout->addWidget(label("此文件无法直接预览，可另存后使用本机应用查看。", "muted"));
    auto actions = new QDialogButtonBox(QDialogButtonBox::Close);
    auto save = actions->addButton("另存为…", QDialogButtonBox::ActionRole);
    save->setEnabled(admin);
    layout->addWidget(actions);
    connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(save, &QPushButton::clicked, &dialog, [&] {
        if (!requireAdmin())
            return;
        auto path = QFileDialog::getSaveFileName(&dialog, "保存附件", name);
        if (path.isEmpty())
            return;
        const auto base = QFileInfo(path).fileName().toLower();
        if (base.startsWith("review-") || base == "engineers.json" || base == "work-items.json" ||
            base == Access::fileName()) {
            Dialogs::info(&dialog, "保存失败", "请勿覆盖工作区数据文件。");
            return;
        }
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit())
            Dialogs::info(&dialog, "保存失败", "请检查保存路径和权限。");
    });
    dialog.exec();
}
