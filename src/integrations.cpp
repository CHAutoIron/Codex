#include "window.h"
#include "dialogs.h"
#include "endpoints.h"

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
            Engineers next;
            QHash<QString, int> counts;
            for (auto name : people)
                ++counts[name];
            for (auto it = people.begin(); it != people.end(); ++it) {
                auto name = it.value();
                auto prior = engineers.entries.value(it.key()).toObject();
                QString owner = counts[name] > 1 ? name + " (" + it.key() + ")" : name;
                next.entries[it.key()] =
                    QJsonObject{{"name", name}, {"owner", owner}, {"role", prior["role"].toString()}};
            }
            classify(next);
        });
        status();
    });
}

void Window::classify(Engineers next) {
    if (!requireAdmin())
        return;
    QDialog dialog(this);
    dialog.setWindowTitle("产品部工程师分类");
    dialog.resize(500, 500);
    auto layout = new QVBoxLayout(&dialog);
    layout->addWidget(label(QString("产品部人员  ·  %1 人").arg(next.entries.size()), "heading"));
    auto hint = label(
        "按 OA 编号保留已有分类。保存后共享名单将与表内人员一致。未分类人员不能指派为指南负责人。", "muted");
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
    connect(save, &QPushButton::clicked, &dialog, &QDialog::accept);
    if (dialog.exec() != QDialog::Accepted) {
        message("人员名单未更改。");
        return;
    }
    for (int i = 0; i < ids.size(); ++i) {
        auto row = next.entries.value(ids[i]).toObject();
        row["role"] = qobject_cast<QComboBox *>(table->cellWidget(i, 2))->currentData().toString();
        next.entries[ids[i]] = row;
    }
    run([this, prior = engineers, next, path = dir] { store->saveEngineers(path, prior, next); },
        [this, next](QString error) {
            if (!error.isEmpty()) {
                Dialogs::info(this, "未保存分类", error);
                return;
            }
            engineers = next;
            updateRows(workspaceRows);
            message(QString("已保存 %1 名产品部人员的分类。").arg(next.entries.size()));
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
        oa.fetch(r.requestId.isEmpty() ? r.id : r.requestId,
                 [this, file, r](QJsonObject obj, QString id, QString error) {
                     status();
                     if (error.isEmpty()) {
                         try {
                             store->fields.parse(obj, id, r.id);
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
