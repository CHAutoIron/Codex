#pragma once
#include "oa.h"
#include "store.h"
#include "view.h"
#include <functional>

class Window final : public QMainWindow {
  public:
    Window(Fields fields, QString home, bool demo);
    ~Window() override;
    void closeEvent(QCloseEvent *ev) override;

  private:
    QSettings cfg;
    QString local, dir, me;
    QStringList members, cols;
    Store store;
    QThread io;
    QObject *worker = new QObject;
    OaClient oa;
    bool demo, working = false, batch = false, stopping = false, loaded = false;
    LibraryModel model;
    Filter filter;
    QTableView *table = new QTableView;
    QStackedWidget *pages = new QStackedWidget;
    QButtonGroup *group = new QButtonGroup(this);
    QLineEdit *search = new QLineEdit;
    QSplitter *split = new QSplitter;
    QLabel *total = label("0", "count"), *notice = label("", "muted"), *location = label("", "muted"),
           *feedback = label("", "muted"), *summary = label("", "muted");
    QLabel *customer = label("", "heading"), *number = label("", "id"), *date = label("", "tiny"),
           *owners = new QLabel;
    QTabWidget *tabs = new QTabWidget;
    QTextBrowser *demand = new QTextBrowser, *opinions = new QTextBrowser, *history = new QTextBrowser;
    QPushButton *auth = button("登入 OA", "user", "accent"), *identity = button("", "settings", "flat"),
                *edit = button("編輯分工", "edit", "accent"), *copy = button("", "copy", "flat"),
                *cancel = button("停止", "", "flat"), *exportBtn = button("匯出", "export"),
                *refresh = button("更新 OA", "refresh");
    QSystemTrayIcon *tray = nullptr;
    QTimer timer;
    QStringList queue;
    int index = 0;
    Report report;
    void controls();
    void configure();
    void login(std::function<void()> continuation = {});
    void ensureLogin(std::function<void()> action);
    QDate lastDay;
    QHash<QString, int> priorTasks;
    void showDetails();
    void filterNow();
    void setColumns(bool restore);
    void updateRows(QList<Record> items, QString focus = {});
    void reload(bool force = false, QString focus = {});
    void editRecord(bool create);
    void fillOwners(QList<Record> rows, QStringList people);
    void importFile();
    void exportSelected(bool ai);
    QList<Record> selected() const;
    void start(QStringList ids);
    void advance();
    void status();
    bool ready();
    void message(QString text);
    void finishReport(const Report &r);
    void run(std::function<void()> task, std::function<void(QString)> then);
    void applyWorkspace(QString path, QString user, QStringList people);
    void alert(const QList<Record> &records);
};
