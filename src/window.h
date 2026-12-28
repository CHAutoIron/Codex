#pragma once
#include "oa.h"
#include "backgroundread.h"
#include "notification.h"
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
    QStringList cols;
    Engineers engineers;
    QList<Record> workspaceRows;
    QString currentOwner() const {
        return demo ? me : engineers.owner(me, userId);
    }
    void classify(Engineers next);
    void addMember();
    void saveRoster(const Engineers &prior, const Engineers &next);
    void configureUpdates();
    void importReview();
    void resetFilters();
    QLineEdit *business = new QLineEdit;
    QLabel *ownerLabel = label("按负责人筛选", "muted");
    QLabel *emptyTitle = label("", "heading"),
           *emptyHint = label("在管理员设置中导入评审或加载本地 XLSX 表格。", "muted");
    QPushButton *kindFilter = button("类型 · 全部", "", "accent");
    QString userId;
    QLabel *avatar = label("客"), *roleHint = label("", "tiny");
    QComboBox *personFilter = new QComboBox;
    QHash<int, QString> selectedNames;
    QListWidget *files = new QListWidget;
    QPushButton *viewFile = button("查看附件", "", "accent");
    QJsonArray tasks;
    QHash<int, QListWidget *> taskLists;
    QString improvement = "订单改进";
    QWidget *workPage(int index, const QString &title);
    void showTasks();
    void editTask(QString category, QJsonObject item = {});
    void updatePeople();
    void updateIdentity(QString name = {}, QString id = {});
    void importPeople();
    void maintain();
    void openReview();
    void openFile();
    void showFile(QString name, QByteArray data);
    std::shared_ptr<Store> store;
    BackgroundRead scan, mailRead;
    bool unavailable = false, closing = false, closeAfterSave = false;
    void stopReads();
    QThread io;
    QObject *worker = new QObject;
    OaClient oa;
    bool demo, working = false, batch = false, stopping = false, loaded = false;
    LibraryModel model;
    Filter filter;
    QTableView *table = new QTableView;
    QStackedWidget *modules = new QStackedWidget;
    QButtonGroup *navigation = new QButtonGroup(this), *categories = new QButtonGroup(this);
    QStackedWidget *pages = new QStackedWidget;
    QButtonGroup *group = new QButtonGroup(this);
    QLineEdit *search = new QLineEdit;
    QPushButton *columns = button("字段", "columns");
    QSplitter *split = new QSplitter;
    QLabel *notice = label("", "muted"), *location = label("", "muted"), *feedback = label("", "muted"),
           *summary = label("", "muted");
    QLabel *customer = label("", "heading"), *number = label("", "id"), *owners = new QLabel;
    QTabWidget *tabs = new QTabWidget;
    QTextBrowser *demand = new QTextBrowser, *opinions = new QTextBrowser, *history = new QTextBrowser;
    QPushButton *auth = button("登录 OA", "user", "accent"),
                *identity = button("管理员登录", "settings", "flat"),
                *refreshOne = button("更新", "refresh", "accent"),
                *edit = button("编辑分工", "edit", "accent"), *copy = button("", "copy", "flat"),
                *cancel = button("停止", "", "flat"), *notify = button("通知", "", "primary");
    QSystemTrayIcon *tray = nullptr;
    QTimer timer;
    struct Query {
        QString input, expected, productionId;
    };
    QList<Query> queue;
    bool updating = false;
    int flagged = 0;
    int index = 0;
    Report report;
    bool admin = false;
    QList<QPushButton *> adminControls;
    void adminSettings();
    void showAnalysis();
    bool loginAdmin();
    bool requireAdmin();
    void lockAdmin();
    void changePassword();
    QString columnGroup;
    QStringList defaultColumns() const;
    void editNote();
    QPlainTextEdit *noteView = new QPlainTextEdit;
    QPushButton *noteEdit = button("编辑备注", "edit", "accent");
    void controls();
    QWidget *reviewPage();
    QHBoxLayout *reviewActions();
    QHBoxLayout *reviewFilters();
    QWidget *reviewList();
    QWidget *reviewDetails();
    void bindReviewShortcuts(QWidget *page);
    void addCategories(QHBoxLayout *row);
    void updateCounts();
    void openMyTasks();
    void reopenGuide();
    void resolveChange(Record record, WriteMode mode);
    void notifyOwners(bool reminder = false);
    QWidget *changePanel = new QWidget;
    QPushButton *ignoreChange = button("一键忽略本次变更");
    QPushButton *compare = button("订单组长初审已变更 · 查看对比", "", "compare");
    QPushButton *reopen = button("指南已下，需要升级指南", "", "primary"),
                *remind = button("指南未下，提醒人员升级", "", "accent");
    std::shared_ptr<Mailbox> mailbox = std::make_shared<Mailbox>();
    QList<Letter> inbox;
    QSet<QString> announced;
    QPushButton *mailButton = button("消息", "", "accent");
    bool pollAgain = false, trayMail = false;
    void checkMailbox(bool force = false);
    void clearMailbox();
    void displayUnread();
    void openInbox();
    void compose(Letter draft = {}, Record task = {}, bool reminder = false);
    QWidget *peopleBar = new QWidget;
    QHBoxLayout *ownerSlot = new QHBoxLayout;
    QWidget *otherFilters = new QWidget;
    void configure();
    void login(std::function<void()> continuation = {}, bool useSaved = false);
    void ensureLogin(std::function<void()> action);
    QDate lastDay;
    QHash<QString, int> priorTasks;
    void showDetails();
    void filterNow();
    void setColumns(bool restore);
    void updateRows(QList<Record> items, QString focus = {});
    void reload(bool force = false, QString focus = {}, QString resultMessage = {});
    void editRecord(bool create);
    void fillOwners(QList<Record> rows);
    void importFile(Sheet source = Sheet::Auto);
    void pasteSheet();
    void exportSelected(bool ai);
    QList<Record> selected() const;
    void start(QStringList ids);
    void updateReviews(const Record *one = nullptr);
    void beginQueue(bool existing);
    void advance();
    void status();
    bool ready();
    void message(QString text);
    void finishReport(const Report &r);
    void run(std::function<void()> task, std::function<void(QString)> then);
    void applyWorkspace(QString path);
    void alert(const QList<Record> &records);
};
