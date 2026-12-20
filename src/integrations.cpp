#include "window.h"
#include "dialogs.h"
#include "endpoints.h"
#include "sheetdownload.h"

namespace {
QString exportKey(Sheet source) {
    return source == Sheet::Orders ? "orders" : "production";
}
QString otherKey(Sheet source) {
    return source == Sheet::Orders ? "production" : "orders";
}
} // namespace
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

bool Window::maintain() {
    QDialog dialog(this);
    dialog.setWindowTitle("接口维护");
    dialog.resize(725, 595);
    auto layout = new QVBoxLayout(&dialog);
    auto tabs = new QTabWidget;
    layout->addWidget(tabs);
    auto main = new QWidget;
    auto form = new QFormLayout(main);
    form->setVerticalSpacing(9);
    tabs->addTab(main, "站点和表格");
    auto site = new QLineEdit(Endpoints::site());
    site->setPlaceholderText("https://oa.example.com");
    form->addRow("OA 根地址", site);
    auto hint = label("请填写两张表各自的 HTTPS 导出链接。测试直连仅检查文件，不导入数据。", "muted");
    hint->setWordWrap(true);
    form->addRow(hint);
    QMap<QString, QLineEdit *> exports;
    QMap<QString, QString> defaults;
    QMap<QString, QPushButton *> probes;
    auto result = label("", "downloadResult");
    result->setWordWrap(true);
    result->setTextInteractionFlags(Qt::TextSelectableByMouse);
    for (auto source : {Sheet::Orders, Sheet::Production}) {
        auto key = exportKey(source);
        auto edit = new QLineEdit(Endpoints::address(key));
        edit->setObjectName(key + "Address");
        edit->setEchoMode(QLineEdit::Password);
        edit->setPlaceholderText("粘贴 XLSX 导出地址");
        edit->setClearButtonEnabled(true);
        exports.insert(key, edit);
        defaults.insert(key, Endpoints::defaultAddress(key));
        auto row = new QHBoxLayout;
        row->addWidget(edit, 1);
        auto test = button("测试直连", "", "accent");
        test->setObjectName(key + "Test");
        probes.insert(key, test);
        row->addWidget(test);
        auto browser = button("浏览器下载");
        browser->setObjectName(key + "Browser");
        row->addWidget(browser);
        connect(browser, &QPushButton::clicked, &dialog, [=, &dialog] {
            const auto other = dialog.findChild<QLineEdit *>(otherKey(source) + "Address");
            const auto url = SheetDownload::normalize(edit->text());
            auto problem = SheetDownload::addressProblem(source, url, other->text());
            if (!problem.isEmpty())
                result->setText(problem);
            else if (!QDesktopServices::openUrl(QUrl(url, QUrl::StrictMode)))
                result->setText("无法启动默认浏览器，请检查系统设置。");
            else
                result->setText("已交给默认浏览器下载。可在“导入评审”中选择下载的 XLSX 文件。");
        });
        form->addRow(source == Sheet::Orders ? "建单明细" : "生产问题", row);
        form->addRow("", label(SheetDownload::fileName(source), "muted"));
    }
    auto reveal = new QCheckBox("显示表格地址");
    auto options = new QHBoxLayout;
    options->addWidget(reveal);
    options->addStretch();
    auto migrate = button("导入旧版链接");
    options->addWidget(migrate);
    connect(migrate, &QPushButton::clicked, &dialog, [exports, reveal, result, &dialog] {
        auto name = QFileDialog::getOpenFileName(&dialog, "选择旧版程序旁的链接配置文件", {},
                                                 "旧版链接配置 (AIOA-exports.private.json)");
        if (name.isEmpty())
            return;
        QFile file(name);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 32768) {
            result->setText("无法读取旧版链接配置文件。");
            return;
        }
        const auto obj = QJsonDocument::fromJson(file.read(32768)).object();
        const auto a = obj["orders"].toString(), b = obj["production"].toString();
        if (!SheetDownload::addressProblem(Sheet::Orders, a, b).isEmpty() ||
            !SheetDownload::addressProblem(Sheet::Production, b, a).isEmpty()) {
            result->setText("旧版文件缺少两条有效且独立的导出链接。");
            return;
        }
        reveal->setChecked(false);
        exports["orders"]->setText(a);
        exports["production"]->setText(b);
        result->setText("已读取两条旧版链接，请核对后保存。");
    });
    auto preset = button("使用默认链接");
    preset->setVisible(!defaults["orders"].isEmpty() && !defaults["production"].isEmpty());
    options->addWidget(preset);
    form->addRow("", options);
    connect(preset, &QPushButton::clicked, &dialog, [exports, defaults, reveal] {
        reveal->setChecked(false);
        for (auto it = exports.begin(); it != exports.end(); ++it)
            it.value()->setText(defaults.value(it.key()));
    });
    connect(reveal, &QCheckBox::toggled, &dialog, [exports](bool enabled) {
        for (auto edit : exports)
            edit->setEchoMode(enabled ? QLineEdit::Normal : QLineEdit::Password);
    });
#ifdef Q_OS_WIN
    form->addRow(label("保存后，导出链接存入本机 Windows 凭据管理器。", "muted"));
#else
    form->addRow(label("本平台仅在本次运行期间保留已修改的表格地址。", "muted"));
#endif
    auto certificate = new QLineEdit(cfg.value("sheets/nasCertificateName").toString());
    certificate->setObjectName("nasCertificateName");
    certificate->setPlaceholderText("选填，仅用于 192.168.2.36:5001，请向 IT 确认域名");
    auto certificateRow = new QHBoxLayout;
    certificateRow->addWidget(certificate, 1);
    auto inspect = button("查看证书", "", "accent");
    inspect->setObjectName("inspectCertificate");
    certificateRow->addWidget(inspect);
    form->addRow("证书域名", certificateRow);
    connect(inspect, &QPushButton::clicked, &dialog, [&dialog] {
        QDialog details(&dialog);
        details.setWindowTitle("文件服务器证书");
        details.resize(560, 350);
        auto layout = new QVBoxLayout(&details);
        layout->addWidget(label("192.168.2.36:5001", "heading"));
        auto report = new QPlainTextEdit;
        report->setReadOnly(true);
        report->setPlainText("正在读取证书，最多等待 8 秒…");
        layout->addWidget(report, 1);
        auto help = label("请和 IT 核对设备对应的完整域名。通配符证书需填写实际主机名。只填域名，不含 "
                          "https://、端口或路径。查看证书不会自动信任它。",
                          "muted");
        help->setWordWrap(true);
        layout->addWidget(help);
        auto back = button("关闭");
        connect(back, &QPushButton::clicked, &details, &QDialog::accept);
        layout->addWidget(back, 0, Qt::AlignRight);
        SheetDownload::inspectCertificate(&details, [report](QString text) { report->setPlainText(text); });
        details.exec();
    });
    auto inBrowser = new QCheckBox("加载表格时使用默认浏览器下载，再选择已下载的 XLSX 文件");
    inBrowser->setObjectName("browserMode");
    inBrowser->setChecked(cfg.value("sheets/useBrowser", false).toBool());
    form->addRow("", inBrowser);
    connect(certificate, &QLineEdit::textChanged, result, &QLabel::clear);
    form->addRow(result);
    for (auto input : exports)
        connect(input, &QLineEdit::textChanged, result, &QLabel::clear);
    auto area = new QScrollArea;
    auto content = new QWidget;
    auto paths = new QFormLayout(content);
    area->setWidget(content);
    area->setWidgetResizable(true);
    tabs->addTab(area, "OA 接口路径");
    QMap<QString, QLineEdit *> inputs;
    for (const auto &route : Endpoints::routes()) {
        auto edit = new QLineEdit(Endpoints::path(route.key));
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
    auto network = new QNetworkAccessManager(&dialog);
    for (auto source : {Sheet::Orders, Sheet::Production}) {
        const auto key = exportKey(source);
        connect(probes[key], &QPushButton::clicked, &dialog, [=, &dialog] {
            const auto url = exports[key]->text();
            const auto title = SheetDownload::fileName(source) + "\n";
            auto problem = SheetDownload::addressProblem(source, url, exports[otherKey(source)]->text());
            if (!problem.isEmpty()) {
                result->setText(title + problem);
                return;
            }
            if (!SheetDownload::validCertificateName(certificate->text())) {
                result->setText("证书域名只填写主机名，请去掉协议、端口、通配符和路径。");
                return;
            }
            auto save = buttons->button(QDialogButtonBox::Save);
            save->setEnabled(false);
            main->setEnabled(false);
            result->setText(title + "正在测试下载…");
            auto done = [guard = QPointer<QDialog>(&dialog), main, save, result, title](QString text) {
                if (!guard)
                    return;
                main->setEnabled(true);
                save->setEnabled(true);
                result->setText(title + text);
            };
            auto reply = SheetDownload::get(*network, url, certificate->text());
            connect(reply, &QNetworkReply::finished, &dialog, [this, reply, source, done] {
                reply->deleteLater();
                QByteArray data;
                auto error = SheetDownload::finish(reply, data);
                if (!error.isEmpty()) {
                    done(error);
                    return;
                }
                auto report = std::make_shared<QString>();
                run(
                    [source, data, report] {
                        auto sheet = Workbook::read(data, source);
                        *report = QString("下载及工作表校验通过。可读取 %1 行，异常 %2 行。未导入数据。")
                                      .arg(sheet.rows.size())
                                      .arg(sheet.issues.size());
                    },
                    [report, done](QString e) { done(e.isEmpty() ? *report : e); });
            });
        });
    }
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto origin = OaClient::originFor(site->text());
        if (origin.isEmpty() && !site->text().trimmed().isEmpty()) {
            Dialogs::info(&dialog, "地址无效", "请填写 OA 根地址，不要包含查询参数。");
            return;
        }
        for (auto source : {Sheet::Orders, Sheet::Production}) {
            auto input = exports[exportKey(source)];
            auto url = SheetDownload::normalize(input->text());
            input->setText(url);
            if (url.isEmpty())
                continue;
            auto error = SheetDownload::addressProblem(source, url, exports[otherKey(source)]->text());
            if (!error.isEmpty()) {
                tabs->setCurrentIndex(0);
                input->setFocus();
                result->setText(SheetDownload::fileName(source) + "\n" + error);
                return;
            }
        }
        for (const auto &route : Endpoints::routes()) {
            auto s = inputs[route.key]->text().trimmed();
            if (!Endpoints::validPath(s)) {
                Dialogs::info(&dialog, "接口路径无效", route.title + " 应为同站路径。");
                return;
            }
        }
        if (!SheetDownload::validCertificateName(certificate->text())) {
            tabs->setCurrentIndex(0);
            result->setText("证书域名只填写主机名，请去掉协议、端口、通配符和路径。");
            certificate->setFocus();
            return;
        }
        cfg.setValue("sheets/nasCertificateName", certificate->text().trimmed().toLower());
        cfg.setValue("sheets/useBrowser", inBrowser->isChecked());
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
        for (auto it = exports.begin(); it != exports.end(); ++it) {
            auto s = it.value()->text().trimmed();
            if ((s != Endpoints::address(it.key()) || !defaults.value(it.key()).isEmpty()) &&
                !Endpoints::setAddress(it.key(), s))
                Dialogs::info(&dialog, "本机保存未完成",
                              "未能更新 Windows 凭据管理器，重启后请重新核对导出地址。");
        }
        dialog.accept();
    });
    return dialog.exec() == QDialog::Accepted;
}

void Window::loadSheet(Sheet source) {
    if (!ready() || demo || !requireAdmin())
        return;
    const auto key = exportKey(source);
    if (Endpoints::address(key).isEmpty() && !maintain())
        return;
    auto url = Endpoints::address(key);
    auto problem = SheetDownload::addressProblem(source, url, Endpoints::address(otherKey(source)));
    if (!problem.isEmpty()) {
        Dialogs::info(this, "请检查表格地址",
                      SheetDownload::fileName(source) + "\n" + problem +
                          "\n请在“管理员设置 → 接口维护”中检查两张表的链接。");
        return;
    }
    if (!requireAdmin())
        return;
    if (cfg.value("sheets/useBrowser", false).toBool()) {
        browserSheet(source, url);
        return;
    }
    message("正在下载 " + SheetDownload::fileName(source));
    auto reply = SheetDownload::get(downloads, url, cfg.value("sheets/nasCertificateName").toString());
    downloading = reply;
    status();
    connect(reply, &QNetworkReply::finished, this, [this, reply, source, url] {
        downloading.clear();
        reply->deleteLater();
        status();
        QByteArray data;
        const auto error = SheetDownload::finish(reply, data);
        if (!error.isEmpty()) {
            message(error);
            if (reply->property("userCancelled").toBool())
                return;
            QMessageBox box(this);
            box.setWindowTitle("表格直连失败");
            box.setTextFormat(Qt::PlainText);
            box.setText(SheetDownload::fileName(source) + "\n" + error);
            box.setInformativeText("也可通过系统默认浏览器下载，完成后选择文件导入。");
            auto browser = box.addButton("浏览器下载并导入", QMessageBox::ActionRole);
            auto back = box.addButton("返回", QMessageBox::RejectRole);
            box.setDefaultButton(back);
            box.exec();
            if (box.clickedButton() == browser && requireAdmin())
                browserSheet(source, url);
            return;
        }
        importSheet(source, data);
    });
}

void Window::browserSheet(Sheet source, const QString &url) {
    if (!QDesktopServices::openUrl(QUrl(SheetDownload::normalize(url), QUrl::StrictMode))) {
        message("无法打开默认浏览器，请检查系统设置。");
        return;
    }
    QMessageBox box(this);
    box.setWindowTitle("从浏览器导入表格");
    box.setText(SheetDownload::fileName(source));
    box.setInformativeText("下载完成后请选择刚下载的 XLSX 文件。请核对文件名和修改时间，避免选中旧表。");
    auto choose = box.addButton("选择已下载的表格", QMessageBox::AcceptRole);
    box.addButton("取消", QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() != choose)
        return;
    const auto file = QFileDialog::getOpenFileName(
        this, "选择 " + SheetDownload::fileName(source),
        QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), "Excel 工作簿 (*.xlsx)");
    if (!file.isEmpty() && requireAdmin())
        importSheet(source, {}, file);
}

void Window::importSheet(Sheet source, QByteArray data, const QString &file) {
    auto out = std::make_shared<Report>();
    message("正在核对已有记录并导入新增指南…");
    run(
        [this, data, source, out, file, path = dir, user = me] {
            *out = file.isEmpty() ? store->importWorkbook(data, source, path, user)
                                  : store->importFile(file, path, user, source);
        },
        [this, out](QString e) {
            if (e.isEmpty())
                finishReport(*out);
            else {
                message(e);
                Dialogs::info(this, "表格导入失败", e);
            }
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
