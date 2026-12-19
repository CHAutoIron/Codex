#include "window.h"
#include <iostream>

namespace {
QPushButton *findButton(QWidget *parent, QString text) {
    for (auto b : parent->findChildren<QPushButton *>())
        if (b->text().startsWith(text))
            return b;
    return nullptr;
}
bool until(std::function<bool()> ready, int ms = 5000) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < ms) {
        QApplication::processEvents(QEventLoop::AllEvents, 15);
        QThread::msleep(5);
    }
    return ready();
}
void require(bool ok, const char *s) {
    if (!ok)
        throw QString::fromUtf8(s);
    std::cout << "PASS  " << s << std::endl;
}
} // namespace
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setOrganizationName("AIOA");
    app.setApplicationName("AIOA-UI-Tests");
    theme(app);
    QTemporaryDir dir;
    Fields f;
    try {
        require(dir.isValid() && f.load("config/fields.json"), "isolated UI test workspace");
        Store db(f);
        for (int i = 0; i < 3; ++i) {
            Record r;
            r.id = QString("MG-000%1").arg(i);
            r.customer = "範例 " + QString::number(i);
            if (i == 2)
                r.electric = "林予安";
            db.save(dir.path(), r, WriteMode::New, "測試");
        }
        Window w(f, dir.path(), true);
        w.resize(1080, 700);
        w.show();
        auto table = w.findChild<QTableView *>();
        auto query = w.findChild<QLineEdit *>();
        require(table && query && until([&] { return table->model()->rowCount() == 3; }),
                "table loads on worker thread");
        query->setText("0001");
        require(until([&] { return table->model()->rowCount() == 1; }) &&
                    table->model()->index(0, 0).data() == "MG-0001",
                "live search");
        query->clear();
        require(until([&] { return table->model()->rowCount() == 3; }), "clear search");
        auto mine = findButton(&w, "我的待辦");
        require(mine, "personal filter available");
        mine->click();
        require(table->model()->rowCount() == 1 && table->model()->index(0, 0).data() == "MG-0002",
                "personal filter");
        findButton(&w, "全部")->click();
        table->selectAll();
        auto batch = findButton(&w, "批次指派");
        require(batch && batch->isEnabled(), "activate batch assignment");
        bool entered = false;
        QTimer::singleShot(80, &w, [&] {
            auto form = qobject_cast<QDialog *>(app.activeModalWidget());
            if (!form)
                return;
            auto boxes = form->findChildren<QComboBox *>();
            if (boxes.size() != 2) {
                form->reject();
                return;
            }
            boxes[0]->setEditText("E");
            boxes[1]->setEditText("M");
            entered = true;
            findButton(form, "補上空缺")->click();
        });
        QTimer cleaner;
        QObject::connect(&cleaner, &QTimer::timeout, &w, [&] {
            if (auto box = qobject_cast<QMessageBox *>(app.activeModalWidget()))
                box->accept();
        });
        cleaner.start(40);
        batch->click();
        require(entered && until([&] { return table->model()->index(0, 4).data() == "M"; }),
                "batch writes and re-reads on UI thread");
        auto rows = db.scan(dir.path(), true).items;
        bool ok = rows.size() == 3;
        for (auto r : rows)
            ok = ok && r.electric == (r.id == "MG-0002" ? "林予安" : "E") && r.mechanical == "M";
        require(ok, "batch retains pre-assigned owners");
        table->selectRow(0);
        auto edit = findButton(&w, "編輯分工");
        require(edit && edit->isEnabled(), "single-record edit");
        QTimer::singleShot(100, &w, [&] {
            auto form = qobject_cast<QDialog *>(app.activeModalWidget());
            if (!form)
                return;
            auto boxes = form->findChildren<QComboBox *>();
            if (boxes.size() != 2) {
                form->reject();
                return;
            }
            boxes[1]->setEditText("NEW");
            form->findChild<QPlainTextEdit *>()->setPlainText("測試備註");
            findButton(form, "儲存")->click();
        });
        edit->click();
        require(until([&] { return table->model()->index(0, 4).data() == "NEW"; }),
                "edit persists and reloads");
        require(!w.grab().isNull(), "Qt window renders");
        w.close();
        return 0;
    } catch (const QString &e) {
        std::cerr << "FAIL " << e.toStdString() << std::endl;
        return 1;
    }
}
