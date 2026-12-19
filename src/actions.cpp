#include "dialogs.h"
#include "window.h"

void Window::message(QString s) {
    feedback->setText(s);
    feedback->setToolTip(s.toHtmlEscaped());
}
void Window::status() {
    notice->setText(oa.online() ? "●  已登入" : oa.busy() ? "正在連線…" : "離線可用");
    auth->setText(oa.online() ? "登出 OA" : "登入 OA");
    identity->setText(me + "  ·  設定");
    location->setText(demo ? "範例工作區" : dir == local ? "本機工作區" : "自訂工作區");
    location->setToolTip(QDir::toNativeSeparators(dir));
    cancel->setVisible(batch || oa.busy());
}
bool Window::ready() {
    if (working || oa.busy() || batch) {
        message("正在處理其他操作，請稍候。");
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
                error = "資料處理失敗，請確認檔案格式及可用記憶體。";
            }
            QMetaObject::invokeMethod(
                this,
                [this, then, error] {
                    working = false;
                    then(error);
                },
                Qt::QueuedConnection);
        },
        Qt::QueuedConnection);
}
void Window::alert(const QList<Record> &records) {
    if (demo || !tray || me.isEmpty())
        return;
    QHash<QString, int> next;
    int newly = 0, late = 0;
    for (const auto &r : records) {
        int roles = r.pendingFor(me);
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
    if (newly || late)
        tray->showMessage("AIOA · 我的待辦",
                          QString("%1 筆新指派或未完成，%2 筆逾期提醒。點選檢視。").arg(newly).arg(late));
}
void Window::reload(bool force, QString focus) {
    if (working)
        return;
    auto snap = std::make_shared<Snapshot>();
    run([this, snap, path = dir, force] { *snap = store.scan(path, force); },
        [this, snap, force, focus](QString e) {
            if (!e.isEmpty()) {
                message(e);
                if (force)
                    Dialogs::info(this, "無法開啟工作區", e + " 可由右上角的設定切換工作目錄。");
                return;
            }
            bool changed =
                force || !loaded || snap->items.size() != model.items.size() || lastDay != QDate::currentDate();
            lastDay = QDate::currentDate();
            if (!changed)
                for (int i = 0; i < snap->items.size(); ++i)
                    if (snap->items.at(i).revision != model.items.at(i).revision) {
                        changed = true;
                        break;
                    }
            if (changed) {
                alert(snap->items);
                updateRows(snap->items, focus);
            }
            if (!loaded || force)
                message(demo ? "這是虛構資料。可試用分工、篩選與匯出，關閉後不保留變更。"
                             : "每 12 秒檢查工作區更新    ·    Ctrl + F 搜尋    ·    Ctrl + E 匯出");
            else if (changed && focus.isEmpty())
                message("已同步工作區的修改。");
            if (!snap->warnings.isEmpty()) {
                message(QString("略過 %1 筆異常檔案，按 F5 查看詳情。").arg(snap->warnings.size()));
                if (force)
                    Dialogs::info(this, "部分資料未載入", "無法讀取部分記錄，已保留原檔。", snap->warnings);
            }
            loaded = true;
        });
}
void Window::configure() {
    if (!ready() || demo)
        return;
    auto path = dir, name = me;
    auto people = members;
    if (Dialogs::preferences(this, path, name, people, local))
        applyWorkspace(path, name, people);
}
void Window::applyWorkspace(QString path, QString user, QStringList people) {
    auto snap = std::make_shared<Snapshot>();
    message("正在讀取工作區…");
    run([this, snap, path] { *snap = store.scan(path, true); },
        [this, snap, path, user, people](QString err) {
            if (!err.isEmpty()) {
                message(err);
                Dialogs::info(this, "未切換工作區", err);
                return;
            }
            dir = path;
            me = user;
            members = people;
            cfg.setValue("path", dir);
            cfg.setValue("me", me);
            cfg.setValue("members", members);
            search->clear();
            group->button(0)->setChecked(true);
            status();
            loaded = true;
            priorTasks.clear();
            alert(snap->items);
            updateRows(snap->items);
            message("工作區已就緒  ·  " + QDir::toNativeSeparators(dir));
            if (!snap->warnings.isEmpty())
                Dialogs::info(this, "注意", "部分記錄無法載入。", snap->warnings);
        });
}
void Window::editRecord(bool create) {
    if (!ready())
        return;
    Record r;
    auto rows = selected();
    if (!create && rows.isEmpty())
        return;
    QStringList people = members;
    people << me;
    for (const auto &x : std::as_const(model.items))
        people << x.electric << x.mechanical;
    people.removeAll("");
    people.removeDuplicates();
    people.sort();
    if (!create) {
        if (rows.size() > 1) {
            fillOwners(rows, people);
            return;
        }
        r = rows.first();
    }
    if (!Dialogs::edit(this, r, people, create))
        return;
    message("正在儲存分工…");
    run([this, r, create, path = dir,
         user = me] { store.save(path, r, create ? WriteMode::New : WriteMode::EditGuide, user); },
        [this, r, create](QString e) {
            if (!e.isEmpty()) {
                QStringList draft{"未儲存草稿",    r.id,  "電氣 " + r.electric, "結構 " + r.mechanical,
                                  "期限 " + r.due, r.note};
                Dialogs::info(this, "儲存未完成", e + " 可從詳細資料複製未儲存的內容。", draft);
            }
            reload(true, e.isEmpty() && create ? r.id : QString());
        });
}
void Window::fillOwners(QList<Record> rows, QStringList people) {
    QString e, m;
    if (!Dialogs::assign(this, int(rows.size()), people, e, m))
        return;
    auto result = std::make_shared<Report>();
    message("正在依序儲存分工…");
    run(
        [this, rows, path = dir, user = me, e, m, result] {
            for (auto r : rows) {
                if (!r.fillVacancies(e, m))
                    continue;
                try {
                    store.save(path, r, WriteMode::EditGuide, user);
                    result->saved++;
                } catch (const QString &error) {
                    result->issues << r.id + "  " + error;
                }
            }
        },
        [this, result, total = rows.size()](QString error) {
            QString summary = QString("已更新 %1 筆，保留 %2 筆原分工，寫入失敗 %3 筆。")
                                  .arg(result->saved)
                                  .arg(total - result->saved - result->issues.size())
                                  .arg(result->issues.size());
            Dialogs::info(this, "批次指派", error.isEmpty() ? summary : error, result->issues);
            reload(true);
        });
}
void Window::importFile() {
    if (!ready())
        return;
    auto file = QFileDialog::getOpenFileName(this, "匯入評審", {}, "JSON / JSONL (*.json *.jsonl)");
    if (file.isEmpty())
        return;
    auto out = std::make_shared<Report>();
    message("正在匯入檔案…");
    run([this, out, file, path = dir, user = me] { *out = store.importFile(file, path, user); },
        [this, out](QString e) {
            if (!e.isEmpty()) {
                message(e);
                Dialogs::info(this, "匯入失敗", e);
                return;
            }
            finishReport(*out);
        });
}
void Window::finishReport(const Report &r) {
    QString text = QString("成功寫入 %1 筆，略過或未完成 %2 筆。").arg(r.saved).arg(r.issues.size());
    if (!r.issues.isEmpty())
        Dialogs::info(this, "匯入結果", text + " 請展開詳細資料查看原因。", r.issues);
    message(text);
    reload(false, r.lastId);
}
void Window::exportSelected(bool ai) {
    if (!ready())
        return;
    auto list = selected();
    if (list.isEmpty())
        return;
    QString ext = ai ? ".jsonl" : ".json";
    QString path = QFileDialog::getSaveFileName(this, QString("匯出已選的 %1 筆評審").arg(list.size()),
                                                "AIOA-" + QDate::currentDate().toString("yyyyMMdd") + ext,
                                                ai ? "JSONL (*.jsonl)" : "JSON (*.json)");
    if (path.isEmpty())
        return;
    if (!path.endsWith(ext, Qt::CaseInsensitive)) {
        path += ext;
        if (QFileInfo::exists(path)) {
            Dialogs::info(this, "檔案已存在", "請指定另一個檔名。");
            return;
        }
    }
    auto n = std::make_shared<int>();
    message("正在匯出…");
    run([this, n, list, ai, path] { *n = store.exportFile(path, list, ai); },
        [this, n, count = list.size()](QString e) {
            if (!e.isEmpty()) {
                Dialogs::info(this, "匯出未完成", e);
                message(e);
            } else
                message(QString("已匯出 %1 筆，略過 %2 筆。").arg(*n).arg(count - *n));
        });
}
void Window::login(std::function<void()> after) {
    if (demo || !ready())
        return;
    LoginInfo info;
    if (!Dialogs::login(this, info))
        return;
    message("正在建立 OA 工作階段…");
    oa.login(info.site, info.user, info.password, info.remember,
             [this, after, user = info.user, remember = info.remember, site = info.site](QString e) {
                 status();
                 if (!e.isEmpty()) {
                     message(e);
                     Dialogs::info(this, "登入未完成", e);
                     return;
                 }
                 cfg.setValue("oa/site", site);
                 if (remember)
                     cfg.setValue("oa/user", user);
                 else
                     cfg.remove("oa/user");
                 message("已登入 " + site + "，可以查詢評審單號。");
                 if (after)
                     after();
             });
    status();
}
void Window::ensureLogin(std::function<void()> action) {
    if (oa.online())
        action();
    else
        login(action);
}
void Window::start(QStringList ids) {
    if (ids.isEmpty() || !ready())
        return;
    queue = std::move(ids);
    batch = true;
    stopping = false;
    index = 0;
    report = Report{};
    status();
    advance();
}
void Window::advance() {
    if (stopping || index >= queue.size() || !oa.online()) {
        if (index < queue.size())
            for (int i = index; i < queue.size(); ++i)
                report.issues << queue.at(i) + "  未執行";
        batch = false;
        queue.clear();
        status();
        finishReport(report);
        return;
    }
    QString q = queue.at(index++);
    status();
    message(QString("正在查詢  %1 / %2     %3").arg(index).arg(queue.size()).arg(q));
    oa.fetch(q, [this, q](QJsonObject obj, QString rid, QString error) {
        if (!error.isEmpty()) {
            report.issues << q + "  " + error;
            QTimer::singleShot(500, this, &Window::advance);
            return;
        }
        auto result = std::make_shared<Record>();
        run(
            [this, obj, rid, q, result, path = dir, who = me] {
                auto record = store.fields.parse(obj, rid, numericId(q) ? QString() : q);
                *result = store.save(path, record, WriteMode::RefreshOA, who);
            },
            [this, q, result](QString e) {
                if (e.isEmpty()) {
                    report.saved++;
                    report.lastId = result->id;
                } else
                    report.issues << q + "  " + e;
                QTimer::singleShot(500, this, &Window::advance);
            });
    });
}
