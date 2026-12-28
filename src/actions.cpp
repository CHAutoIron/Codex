#include "dialogs.h"
#include "window.h"
#include "security.h"

void Window::message(QString s) {
    feedback->setText(s);
    feedback->setToolTip(s.toHtmlEscaped());
}
void Window::status() {
    if (!demo && !oa.online() && !me.isEmpty())
        updateIdentity();
    for (auto control : adminControls)
        control->setEnabled(admin);
    mailButton->setVisible(!demo && (admin || !userId.isEmpty()));
    identity->setText(admin ? "管理员设置" : "管理员登录");
    identity->setStyleSheet(admin ? "QPushButton{background:#e3f6ef;color:#076d50;}" : "");
    identity->setToolTip(admin ? "管理模式已开启，点击可退出管理" : "登录管理员并设置工作区");
    roleHint->setText(admin ? "管理模式    双击编辑分工    Ctrl / Shift 多选" : "可筛选和编辑备注");
    roleHint->setVisible(admin || !me.isEmpty());
    avatar->setText(me.isEmpty() ? "客" : me.right(2));
    avatar->setToolTip(userId.isEmpty() ? "未登录" : html("OA ID " + userId));
    avatar->setAccessibleName(me.isEmpty() ? "未登录" : me);
    notice->setText(oa.online() ? "●  已登录" : oa.busy() ? "正在连接…" : "离线可用");
    auth->setText(oa.online() ? "退出 OA" : "登录 OA");
    location->setText(demo                   ? "示例工作区"
                      : dir == local         ? "本机工作区"
                      : dir.startsWith("//") ? "局域网共享"
                                             : "自定义工作区");
    location->setToolTip(QDir::toNativeSeparators(dir));
    cancel->setVisible(batch || oa.busy());
    refreshOne->setEnabled(admin && !batch && !oa.busy());
}
bool Window::ready() {
    if (closing)
        return false;
    if (scan.busy()) {
        message("正在读取工作目录，可随时关闭窗口。");
        return false;
    }
    if (working || oa.busy() || batch) {
        message("正在处理其他操作，请稍候。");
        return false;
    }
    return true;
}
void Window::run(std::function<void()> task, std::function<void(QString)> then) {
    Q_ASSERT(!working);
    working = true;
    QMetaObject::invokeMethod(
        worker,
        [this, task = std::move(task), then = std::move(then)] {
            QString error;
            try {
                task();
            } catch (const QString &s) {
                error = s;
            } catch (const std::exception &) {
                error = "数据处理失败，请确认文件格式及可用内存。";
            }
            QMetaObject::invokeMethod(
                this,
                [this, then, error] {
                    working = false;
                    const bool requested = std::exchange(closeAfterSave, false);
                    then(error);
                    if (requested && error.isEmpty())
                        close();
                },
                Qt::QueuedConnection);
        },
        Qt::QueuedConnection);
}
void Window::alert(const QList<Record> &records) {
    if (demo || !tray || me.isEmpty())
        return;
    QHash<QString, int> next;
    const auto owner = currentOwner();
    int newly = 0, late = 0;
    for (const auto &r : records) {
        int roles = r.pendingFor(owner);
        if (roles == 0)
            continue;
        int old = priorTasks.value(r.id, 0);
        if (roles & ~old)
            newly++;
        if (r.overdue() && !(old & 4))
            late++;
        next.insert(r.id, roles | (r.overdue() ? 4 : 0));
    }
    priorTasks.swap(next);
    if (newly || late) {
        trayMail = false;
        tray->showMessage("AIOA · 我的待办",
                          QString("%1 条新指派或未完成，%2 条逾期提醒。点击查看。").arg(newly).arg(late));
    }
}
void Window::reload(bool force, QString focus, QString resultMessage) {
    if (closing || working || scan.busy())
        return;
    if (force)
        checkMailbox(true);
    auto snap = std::make_shared<Snapshot>();
    if (!loaded && !unavailable)
        message("正在读取工作目录，可随时关闭窗口。");
    scan.start(
        [db = store, snap, path = dir, force] { *snap = db->scan(path, force); },
        [this, snap, force, focus, resultMessage](QString e) {
            const bool recovered = unavailable;
            unavailable = !e.isEmpty();
            if (admin && (!snap->administrator || !e.isEmpty())) {
                lockAdmin();
            }
            if (!e.isEmpty()) {
                message(e + " 将自动重试，可登录管理员切换目录。");
                return;
            }
            bool changed = force || !loaded || snap->items.size() != workspaceRows.size() ||
                           snap->engineers.entries != engineers.entries || lastDay != QDate::currentDate();
            lastDay = QDate::currentDate();
            if (!changed)
                for (int i = 0; i < snap->items.size(); ++i)
                    if (snap->items.at(i).revision != workspaceRows.at(i).revision) {
                        changed = true;
                        break;
                    }
            engineers = snap->engineers;
            if (snap->tasks != tasks) {
                tasks = snap->tasks;
                showTasks();
                updatePeople();
            }
            if (changed) {
                alert(snap->items);
                updateRows(snap->items, focus);
            }
            if (!resultMessage.isEmpty())
                message(resultMessage);
            else if (!loaded || force || recovered)
                message(demo ? "这是虚构数据。可试用分工、筛选与导出，关闭后不保留变更。"
                             : "每 12 秒检查工作区更新    ·    Ctrl + F 搜索    ·    F5 刷新");
            else if (changed && focus.isEmpty())
                message("已同步工作区的修改。");
            if (!snap->warnings.isEmpty()) {
                message(QString("跳过 %1 条异常文件，按 F5 查看详情。").arg(snap->warnings.size()));
                if (force)
                    Dialogs::info(this, "部分数据未加载", "无法读取部分记录，已保留原文件。", snap->warnings);
            }
            loaded = true;
        },
        [this] {
            unavailable = true;
            message("工作目录响应较慢。可继续等待、关闭窗口或登录管理员切换至本机工作区。");
        });
}
void Window::configure() {
    if (demo || !requireAdmin())
        return;
    auto path = dir;
    if (!Dialogs::preferences(this, path, me, local))
        return;
    if (path == dir)
        return;
    if (!requireAdmin())
        return;
    applyWorkspace(path);
}
void Window::applyWorkspace(QString path) {
    auto snap = std::make_shared<Snapshot>();
    if (path != dir)
        lockAdmin();
    message("正在读取工作区…");
    scan.start([db = store, snap, path] { *snap = db->scan(path, true); },
               [this, snap, path](QString err) {
                   if (!err.isEmpty()) {
                       message(err);
                       Dialogs::info(this, "未切换工作区", err);
                       return;
                   }
                   clearMailbox();
                   unavailable = false;
                   dir = path;
                   tasks = snap->tasks;
                   showTasks();
                   engineers = snap->engineers;
                   cfg.setValue("path", dir);
                   cfg.remove("me");
                   resetFilters();
                   search->clear();
                   group->button(0)->setChecked(true);
                   status();
                   loaded = false;
                   priorTasks.clear();
                   alert(snap->items);
                   updateRows(snap->items);
                   checkMailbox(true);
                   loaded = true;
                   message("工作区已就绪  ·  " + QDir::toNativeSeparators(dir));
                   if (!snap->warnings.isEmpty())
                       Dialogs::info(this, "注意", "部分记录无法加载。", snap->warnings);
               });
}
void Window::editRecord(bool create) {
    if (!ready() || !requireAdmin())
        return;
    Record r;
    auto rows = selected();
    if (!create && rows.isEmpty())
        return;
    if (!create) {
        if (rows.size() > 1) {
            fillOwners(rows);
            return;
        }
        r = rows.first();
    }
    if (!Dialogs::edit(this, r, engineers, create))
        return;
    message("正在保存分工…");
    run([this, r, create, path = dir,
         user = me] { store->save(path, r, create ? WriteMode::New : WriteMode::EditGuide, user); },
        [this, r, create](QString e) {
            if (!e.isEmpty()) {
                QStringList draft{"未保存草稿",    r.id,  "电气 " + r.electric, "结构 " + r.mechanical,
                                  "期限 " + r.due, r.note};
                for (auto name :
                     {"开始时间", "指南预计用时", "结构用时", "电气用时", "结构完成时间", "电气完成时间"})
                    if (!r.field(name).isEmpty())
                        draft << QString(name) + " " + r.field(name);
                Dialogs::info(this, "保存未完成", e + " 可从详细信息复制未保存的内容。", draft);
            }
            reload(true, e.isEmpty() && create ? r.id : QString());
        });
}
void Window::fillOwners(QList<Record> rows) {
    QString e, m, due;
    WorkPlan plan;
    if (!Dialogs::assign(this, int(rows.size()), engineers, e, m, due, plan))
        return;
    auto result = std::make_shared<Report>();
    message("正在依序保存分工…");
    run(
        [this, rows, path = dir, user = me, e, m, due, plan, result] {
            for (auto r : rows) {
                if (!r.fillVacancies(e, m, due, plan))
                    continue;
                try {
                    store->save(path, r, WriteMode::EditGuide, user);
                    result->saved++;
                } catch (const QString &error) {
                    result->issues << r.id + "  " + error;
                }
            }
        },
        [this, result, total = rows.size()](QString error) {
            QString summary = QString("已更新 %1 条，保留 %2 条原分工，写入失败 %3 条。")
                                  .arg(result->saved)
                                  .arg(total - result->saved - result->issues.size())
                                  .arg(result->issues.size());
            Dialogs::info(this, "批量指派", error.isEmpty() ? summary : error, result->issues);
            reload(true);
        });
}
void Window::importFile(Sheet source) {
    if (!requireAdmin())
        return;
    const bool workbook = source != Sheet::Auto;
    const auto title = source == Sheet::Orders       ? "选择建单明细（硬件）"
                       : source == Sheet::Production ? "选择生产问题（需升级指南明细-工艺更新）"
                                                     : "导入评审";
    const auto filter = workbook ? "Excel 工作簿 (*.xlsx)" : "数据文件 (*.xlsx *.json *.jsonl)";
    const auto file = QFileDialog::getOpenFileName(this, title, {}, filter);
    if (file.isEmpty() || !requireAdmin())
        return;
    if (modules->currentIndex() != 1)
        navigation->button(1)->click();
    auto out = std::make_shared<Report>();
    message(workbook ? "正在解析本地工作簿并合并记录…" : "正在导入文件…");
    run([this, out, file, source, path = dir,
         user = me] { *out = store->importFile(file, path, user, source); },
        [this, out](QString e) {
            if (!e.isEmpty()) {
                message(e);
                Dialogs::info(this, "导入失败", e);
                return;
            }
            finishReport(*out);
        });
}
void Window::pasteSheet() {
    if (!requireAdmin())
        return;
    QDialog dialog(this);
    dialog.setWindowTitle("从 Excel/WPS 粘贴");
    dialog.resize(700, 465);
    auto layout = new QVBoxLayout(&dialog);
    auto hint = label("在“硬件”或“需升级指南明细-工艺更新”中，从第 2 "
                      "行表头开始选中完整数据区域。复制后在下方按 Ctrl+V。请勿选择整张空白工作表。",
                      "muted");
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto input = new QPlainTextEdit;
    input->setObjectName("sheetCells");
    input->setLineWrapMode(QPlainTextEdit::NoWrap);
    input->setPlaceholderText("在这里粘贴表头和数据，保留所有列");
    input->setTabChangesFocus(true);
    layout->addWidget(input, 1);
    auto summary = label("先检查数据，再确认导入。检查不会修改工作区。", "muted");
    summary->setObjectName("pasteSummary");
    summary->setWordWrap(true);
    layout->addWidget(summary);
    auto buttons = new QHBoxLayout;
    buttons->addStretch();
    auto cancel = button("取消");
    auto preview = button("检查数据", "", "accent");
    auto apply = button("确认导入", "", "primary");
    apply->setEnabled(false);
    for (auto b : {cancel, preview, apply})
        buttons->addWidget(b);
    layout->addLayout(buttons);
    auto book = std::make_shared<Workbook>();
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(input, &QPlainTextEdit::textChanged, &dialog, [=] {
        apply->setEnabled(false);
        summary->setText("点击“检查数据”核对表格类型和行数。");
    });
    connect(preview, &QPushButton::clicked, &dialog, [=] {
        apply->setEnabled(false);
        try {
            *book = Workbook::fromCells(input->toPlainText());
            const bool production = book->rows.first().record.category() == ReviewType::Production;
            summary->setText(QString("%1  ·  可导入 %2 行，异常 %3 行。确认后按单号合并。%4")
                                 .arg(production ? "生产问题" : "建单明细")
                                 .arg(book->rows.size())
                                 .arg(book->issues.size())
                                 .arg(book->issues.isEmpty() ? QString() : "\n" + book->issues.first()));
            apply->setEnabled(true);
        } catch (const QString &error) {
            summary->setText(error);
        }
    });
    connect(apply, &QPushButton::clicked, &dialog, &QDialog::accept);
    if (dialog.exec() != QDialog::Accepted || !apply->isEnabled() || !requireAdmin())
        return;
    auto out = std::make_shared<Report>();
    message("正在合并表格记录…");
    run([this, book, out, path = dir, user = me] { *out = store->importRows(*book, path, user); },
        [this, out](QString error) {
            if (error.isEmpty())
                finishReport(*out);
            else {
                message(error);
                Dialogs::info(this, "表格导入失败", error);
            }
        });
}

void Window::finishReport(const Report &r) {
    QString text = QString("写入 %1 条，更新 %2 条，跳过已有 %3 条，异常 %4 条。")
                       .arg(r.saved)
                       .arg(r.updated)
                       .arg(r.skipped)
                       .arg(r.issues.size());
    if (!r.issues.isEmpty())
        Dialogs::info(this, "导入结果", text + " 请展开详细信息查看原因。", r.issues);
    message(text);
    reload(false, r.lastId);
}
void Window::exportSelected(bool ai) {
    if (!ready() || !requireAdmin())
        return;
    auto list = selected();
    if (list.isEmpty())
        return;
    QString ext = ai ? ".jsonl" : ".json";
    QString path = QFileDialog::getSaveFileName(this, QString("导出已选的 %1 条评审").arg(list.size()),
                                                "AIOA-" + QDate::currentDate().toString("yyyyMMdd") + ext,
                                                ai ? "JSONL (*.jsonl)" : "JSON (*.json)");
    if (path.isEmpty())
        return;
    if (!path.endsWith(ext, Qt::CaseInsensitive)) {
        path += ext;
        if (QFileInfo::exists(path)) {
            Dialogs::info(this, "文件已存在", "请指定另一个文件名。");
            return;
        }
    }
    auto n = std::make_shared<int>();
    message("正在导出…");
    run([this, n, list, ai, path, workspace = dir] { *n = store->exportFile(workspace, path, list, ai); },
        [this, n, count = list.size()](QString e) {
            if (!e.isEmpty()) {
                Dialogs::info(this, "导出未完成", e);
                message(e);
            } else
                message(QString("已导出 %1 条，跳过 %2 条。").arg(*n).arg(count - *n));
        });
}
void Window::login(std::function<void()> after, bool useSaved) {
    if (demo || !ready())
        return;
    LoginInfo info;
    if (useSaved && cfg.value("oa/automatic").toBool()) {
        const auto site = OaClient::originFor(cfg.value("oa/site").toString());
        const auto user = cfg.value("oa/user").toString();
        if (!site.isEmpty() && !user.isEmpty())
            info = {site, user, Security::read(site, user), true, true};
    }
    if (info.password.isEmpty() && !Dialogs::login(this, info))
        return;
    message("正在创建 OA 会话…");
    oa.login(info.site, info.user, info.password, info.remember,
             [this, after, user = info.user, remember = info.remember, automatic = info.automatic,
              site = info.site](QString e) {
                 status();
                 if (!e.isEmpty()) {
                     cfg.remove("oa/automatic");
                     message(e);
                     Dialogs::info(this, "登录未完成", e);
                     return;
                 }
                 cfg.setValue("oa/site", site);
                 cfg.setValue("oa/automatic", automatic);
                 if (remember)
                     cfg.setValue("oa/user", user);
                 else
                     cfg.remove("oa/user");
                 oa.profile([this, after](QString name, QString id, QString error) {
                     updateIdentity(name, id);
                     status();
                     message(error.isEmpty() ? "已登录 OA · " + name : error);
                     if (after && oa.online())
                         after();
                 });
                 status();
             });
    status();
}
void Window::ensureLogin(std::function<void()> action) {
    if (oa.online())
        action();
    else
        login(action, true);
}
void Window::start(QStringList ids) {
    if (!requireAdmin())
        return;
    queue.clear();
    for (const auto &id : std::as_const(ids))
        queue.append({id, numericId(id) ? QString() : id, {}});
    beginQueue(false);
}

void Window::updateReviews(const Record *one) {
    if (!requireAdmin())
        return;
    queue.clear();
    auto enqueue = [this](const Record &r) {
        const auto mark = r.reviewNumber();
        if (!mark.isEmpty())
            queue.append({r.requestId.isEmpty() ? mark : r.requestId, mark,
                          r.category() == ReviewType::Production ? r.id : QString()});
    };
    if (one)
        enqueue(*one);
    else
        for (const auto &r : std::as_const(model.items))
            if (batchReview(r.id))
                enqueue(r);
    beginQueue(true);
}

void Window::beginQueue(bool existing) {
    if (queue.isEmpty())
        return;
    flagged = 0;
    updating = existing;
    batch = true;
    stopping = false;
    index = 0;
    report = Report{};
    status();
    advance();
}
void Window::advance() {
    if (closing)
        return;
    if (stopping || index >= queue.size() || !oa.online()) {
        if (index < queue.size())
            for (int i = index; i < queue.size(); ++i)
                report.issues << queue.at(i).input + "  未运行";
        batch = false;
        queue.clear();
        status();
        if (!updating) {
            finishReport(report);
            return;
        }
        const auto text = QString("已更新 %1 条评审，其中 %2 条评审变更待处理，未更新 %3 条。")
                              .arg(report.saved)
                              .arg(flagged)
                              .arg(report.issues.size());
        message(text);
        if (!report.issues.isEmpty())
            Dialogs::info(this, "更新评审结果", text, report.issues);
        reload(false, {}, text);
        return;
    }
    const auto query = queue.at(index++);
    const auto q = query.expected.isEmpty() ? query.input : query.expected;
    status();
    message(QString("正在查询  %1 / %2     %3").arg(index).arg(queue.size()).arg(q));
    oa.fetch(query.input, [this, q, query](QJsonObject obj, QString rid, QString error) {
        if (!error.isEmpty()) {
            report.issues << q + "  " + error;
            QTimer::singleShot(500, this, &Window::advance);
            return;
        }
        auto result = std::make_shared<Record>();
        run(
            [this, obj, rid, query, result, path = dir, who = me, existing = updating] {
                auto record = store->fields.parse(obj, rid, query.expected);
                *result = store->save(path, record,
                                      existing ? WriteMode::UpdateExisting : WriteMode::RefreshOA, who,
                                      query.productionId);
            },
            [this, q, result](QString e) {
                if (e.isEmpty()) {
                    report.saved++;
                    if (result->hasChanges())
                        ++flagged;
                    report.lastId = result->id;
                } else
                    report.issues << q + "  " + e;
                QTimer::singleShot(500, this, &Window::advance);
            });
    });
}

void Window::reopenGuide() {
    if (!requireAdmin())
        return;
    const auto rows = selected();
    if (rows.size() != 1 || !rows.first().hasChanges())
        return;
    auto record = rows.first();
    if (Dialogs::reopen(this, record))
        resolveChange(record, WriteMode::ReopenGuide);
}

void Window::resolveChange(Record record, WriteMode mode) {
    run([this, record, mode, path = dir, actor = me] { store->save(path, record, mode, actor); },
        [this, record, mode](QString error) {
            if (!error.isEmpty()) {
                if (mode == WriteMode::ReminderSent)
                    error.prepend("站内提醒已发出，但未保存处理结果，请先核对消息，避免重复发送。\n");
                Dialogs::info(this, "未保存评审变更处理结果", error);
            }
            reload(true, error.isEmpty() && mode == WriteMode::ReopenGuide ? record.id : QString());
        });
}
