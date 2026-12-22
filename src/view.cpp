#include "view.h"
QString html(QString s) {
    return s.toHtmlEscaped().replace("\n", "<br>");
}
QStringList views() {
    return {"全部", "待指派", "编写中", "已完成", "我的待办", "已逾期"};
}
QIcon brand() {
    QIcon icon;
    for (int n : {16, 24, 32, 48, 64, 128, 256}) {
        QPixmap img(n, n);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(n / 48., n / 48.);
        QLinearGradient g(0, 0, 42, 48);
        g.setColorAt(0, QColor("#407ffd"));
        g.setColorAt(1, QColor("#1840bc"));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawRoundedRect(QRectF(0, 0, 48, 48), 12, 12);
        p.setPen(QPen(QColor("#9fc8ff"), 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF(QVector<QPointF>{{10, 17}, {10, 36}, {27, 36}}));
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawRoundedRect(QRectF(15, 10, 22, 21), 4, 4);
        p.setPen(QPen(QColor("#2855cf"), 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF(QVector<QPointF>{{21, 21}, {24, 24}, {31, 17}}));
        p.end();
        icon.addPixmap(img);
    }
    return icon;
}
QIcon glyph(QString key, QString color) {
    QPixmap img(48, 48);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.scale(2, 2);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(color), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    auto line = [&](int a, int b, int c, int d) { p.drawLine(a, b, c, d); };
    if (key == "plus") {
        line(12, 4, 12, 20);
        line(4, 12, 20, 12);
    }
    if (key == "export") {
        line(12, 3, 12, 15);
        line(7, 10, 12, 15);
        line(17, 10, 12, 15);
        p.drawPolyline(QPolygonF(QVector<QPointF>{{4, 15}, {4, 20}, {20, 20}, {20, 15}}));
    }
    if (key == "search") {
        p.drawEllipse(QRectF(3, 3, 13, 13));
        line(15, 15, 21, 21);
    }
    if (key == "columns") {
        p.drawRoundedRect(QRectF(3, 4, 18, 16), 2, 2);
        line(9, 4, 9, 20);
        line(15, 4, 15, 20);
    }
    if (key == "user") {
        p.drawEllipse(QRectF(8, 3, 8, 8));
        p.drawArc(QRectF(4, 14, 16, 13), 0, 180 * 16);
    }
    if (key == "edit") {
        p.drawPolygon(QPolygonF(QVector<QPointF>{{4, 20}, {5, 15}, {17, 3}, {21, 7}, {9, 19}}));
        line(14, 6, 18, 10);
    }
    if (key == "refresh") {
        p.drawArc(QRectF(4, 4, 16, 16), -15 * 16, -295 * 16);
        line(19, 3, 19, 9);
        line(19, 9, 13, 9);
    }
    if (key == "copy") {
        p.drawRoundedRect(QRectF(8, 8, 12, 13), 2, 2);
        p.drawPolyline(QPolygonF(QVector<QPointF>{{4, 16}, {4, 3}, {15, 3}, {15, 5}}));
    }
    if (key == "settings") {
        line(3, 7, 7, 7);
        line(12, 7, 21, 7);
        line(3, 17, 12, 17);
        line(17, 17, 21, 17);
        p.drawEllipse(QRectF(7, 4.5, 5, 5));
        p.drawEllipse(QRectF(12, 14.5, 5, 5));
    }
    if (key == "folder") {
        p.drawPolygon(QPolygonF(QVector<QPointF>{{3, 5}, {10, 5}, {12, 8}, {21, 8}, {21, 20}, {3, 20}}));
    }
    p.end();
    img.setDevicePixelRatio(2);
    return QIcon(img);
}
QPushButton *button(QString title, QString icon, QString style) {
    auto b = new QPushButton(title);
    b->setCursor(Qt::PointingHandCursor);
    b->setObjectName(style);
    if (!icon.isEmpty()) {
        b->setIcon(glyph(icon, style == "primary" ? "#ffffff" : style == "accent" ? "#2454CE" : "#465977"));
        b->setIconSize(QSize(17, 17));
    }
    b->setAutoDefault(false);
    return b;
}
QLabel *label(QString text, QString name) {
    auto l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(name);
    return l;
}
void theme(QApplication &app) {
    QLocale::setDefault(QLocale(QLocale::Chinese, QLocale::China));
    auto translator = new QTranslator(&app);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    const auto translations = QLibraryInfo::location(QLibraryInfo::TranslationsPath);
#else
    const auto translations = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
#endif
    if (translator->load("qt_zh_CN", app.applicationDirPath() + "/translations") ||
        translator->load("qtbase_zh_CN", app.applicationDirPath() + "/translations") ||
        translator->load("qtbase_zh_CN", translations))
        app.installTranslator(translator);
    app.setApplicationVersion(AIOA_VERSION);
    app.setStyle("Fusion");
    QFont font;
#ifdef Q_OS_WIN
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    // Windows 7 ships Microsoft YaHei. The UI variant is not always installed.
    const auto families = QFontDatabase().families();
    for (auto family : {"Microsoft YaHei", "微软雅黑", "Noto Sans CJK SC", "SimSun", "宋体"}) {
        if (families.contains(family)) {
            font.setFamily(family);
            break;
        }
    }
#else
    font.setFamilies({"Microsoft YaHei UI", "Microsoft YaHei", "Segoe UI"});
#endif
#else
    font.setFamilies({"Noto Sans CJK SC", "Source Han Sans SC"});
#endif
    font.setPixelSize(14);
    app.setFont(font);
    auto palette = app.style()->standardPalette();
    palette.setColor(QPalette::Window, Qt::white);
    palette.setColor(QPalette::WindowText, QColor("#192943"));
    palette.setColor(QPalette::Base, Qt::white);
    palette.setColor(QPalette::Text, QColor("#192943"));
    palette.setColor(QPalette::Highlight, QColor("#2759d5"));
    palette.setColor(QPalette::HighlightedText, Qt::white);
    palette.setColor(QPalette::PlaceholderText, QColor("#7c8aa1"));
    app.setPalette(palette);
    app.setStyleSheet(R"CSS(
    QWidget{color:#192943;}
    QMainWindow,QWidget#body{background:#f4f7fb;}
    QDialog,QMenu,QWidget#top,QFrame#panel{background:white;}
    QWidget#top{border-bottom:1px solid #e0e6ee;}
    QFrame#panel{border:1px solid #dee6ef;border-radius:12px;}
    QLabel#brand{font-weight:800;font-size:21px;color:#172c58;}
    QLabel#subtitle{font-size:15px;font-weight:600;color:#445676;}
    QLabel#title{font-size:24px;font-weight:700;letter-spacing:1px;}
    QLabel#heading{font-weight:700;font-size:18px;}
    QLabel#id{color:#2454c6;font-size:14px;font-weight:600;}
    QLabel#muted,QLabel#tiny{color:#65768e;font-size:13px;}
    QLabel#tiny{font-size:12px;}
    QLabel#count{color:#2454ca;background:#e5edff;border-radius:9px;padding:3px 10px;font-weight:600;}
    QLabel#warning{color:#975106;background:#fff5e4;padding:8px;border-radius:6px;}
    QLineEdit,QComboBox,QPlainTextEdit,QDateEdit,QDateTimeEdit,QDoubleSpinBox{background:white;border:1px solid #d6deea;border-radius:7px;padding:7px;selection-background-color:#2555ce;}
    QLineEdit:focus,QPlainTextEdit:focus,QComboBox:focus,QDateEdit:focus,QDateTimeEdit:focus,QDoubleSpinBox:focus{border:1px solid #447af0;}
    QLineEdit:disabled,QDateEdit:disabled{background:#f2f5fa;color:#7d899c;}
    QPushButton{background:white;padding:8px 13px;font-weight:500;color:#354867;border:1px solid #d5dfeb;border-radius:7px;}
    QPushButton:hover{background:#f1f6ff;color:#1d4cbb;border-color:#b1c8f5;}
    QPushButton:pressed{background:#e6eeff;}
    QPushButton#primary{background:#2859d7;color:white;border:1px solid #2859d7;font-weight:600;}
    QPushButton#primary:hover{background:#1743b7;}
    QPushButton#flat{background:transparent;border:0;padding:6px 8px;}
    QPushButton#flat:hover{background:#edf2fa;}
    QPushButton#accent{background:#eef4ff;color:#2153ca;border:1px solid #e2ebff;padding:6px 10px;}
    QPushButton#accent:hover{background:#dae7ff;}
    QPushButton#module{background:transparent;color:#536580;font-size:15px;padding:10px 10px;border:none;border-bottom:3px solid transparent;border-radius:0;}
    QPushButton#module:hover{background:#f4f7fc;}
    QPushButton#module:checked{color:#2153ca;border-color:#2859d7;font-weight:700;}
    QPushButton#category{padding:8px 9px;border-color:#dde4f0;color:#435572;}
    QPushButton#category:checked{background:#203e77;color:white;border-color:#203e77;font-weight:600;}
    QPushButton#pill{border:1px solid transparent;color:#536580;background:transparent;padding:6px 4px;font-size:13px;}
    QPushButton#compare{color:#8c4809;background:#fff3d9;border:1px solid #ffe2a6;padding:5px;font-size:13px;}
    QPushButton#compare:hover{background:#ffe7b7;}
    QPushButton#pill:hover{background:#eaf0fa;}
    QPushButton#pill:checked{color:#1f51c6;background:#e4edff;font-weight:700;}
    QPushButton:disabled,QPushButton#primary:disabled,QPushButton#accent:disabled{color:#9aa8ba;background:#f5f7fa;border-color:#e2e7ec;}
    QPushButton::menu-indicator{width:0;height:0;}
    QMenu{border:1px solid #dce3ef;padding:5px;}
    QMenu::item{padding:8px 21px 8px 14px;}
    QMenu::item:selected{background:#ebf2ff;color:#204cca;}
    QMenu::separator{height:1px;background:#e2e8f0;margin:4px 0;}
    QTableView{background:#fff;border:0;outline:0;selection-background-color:#e9f1ff;selection-color:#193775;}
    QHeaderView{border:none;background:#f5f8fc;}
    QHeaderView::section{background:#f5f8fc;color:#5b6c83;font-weight:600;font-size:13px;text-align:left;border:none;border-bottom:1px solid #e2e9f1;padding:10px 4px 10px 10px;}
    QTabWidget::pane{border:none;border-top:1px solid #e1e7f0;top:-1px;}
    QTabBar::tab{margin-right:5px;padding:10px 2px;color:#64748b;border-bottom:2px solid transparent;}
    QTabBar::tab:selected{color:#2153cd;border-bottom:2px solid #285bdb;font-weight:700;}
    QTextBrowser{background:white;border:0;padding:0;}
    QFrame#rule{background:#e6edf5;border:none;max-height:1px;min-height:1px;}
    QToolTip{background:white;color:#213657;border:1px solid #d8e1ef;padding:5px;}
    QSplitter::handle{background:transparent;}
    QScrollBar:vertical{width:10px;background:transparent;}
    QScrollBar:horizontal{height:10px;background:transparent;}
    QScrollBar::handle{background:#ced9e7;border-radius:4px;min-height:28px;min-width:28px;}
    QScrollBar::add-line,QScrollBar::sub-line{height:0;width:0;}
    QCheckBox{spacing:7px;}
    )CSS");
    app.setWindowIcon(brand());
}
void LibraryModel::replace(QList<Record> next, QStringList columns) {
    beginResetModel();
    items = std::move(next);
    cols = std::move(columns);
    hay.clear();
    for (const auto &r : std::as_const(items)) {
        QString s = QStringList{r.id,        r.reviewNumber(), r.customer, r.electric,     r.mechanical,
                                r.requestId, r.note,           r.due,      r.requirement()}
                        .join(' ');
        for (const auto &obj : {r.demand, r.opinions, r.order})
            for (auto it = obj.begin(); it != obj.end(); ++it)
                s += " " + it.key() + " " + joinValue(it.value());
        hay << s.toCaseFolded();
    }
    endResetModel();
}
QVariant LibraryModel::headerData(int i, Qt::Orientation o, int role) const {
    if (o == Qt::Horizontal && role == Qt::DisplayRole)
        return cols.value(i);
    return {};
}
QVariant LibraryModel::data(const QModelIndex &i, int role) const {
    if (!i.isValid())
        return {};
    const auto &r = items.at(i.row());
    auto col = cols.at(i.column());
    if (role == Qt::DisplayRole)
        return r.field(col);
    if (role == Qt::UserRole)
        return col == "导入日期" ? r.imported : r.field(col);
    if (role == Qt::UserRole + 1)
        return col;
    if (role == Qt::UserRole + 2)
        return r.overdue();
    if (role == Qt::UserRole + 3)
        return (col == "电气负责人" && r.eDone) || (col == "结构负责人" && r.mDone);
    if (role == Qt::BackgroundRole && r.hasChanges())
        return QColor("#fff2d5");
    if (role == Qt::ToolTipRole && col == "评审单号" && r.category() == ReviewType::Production)
        return QString("%1\n生产订单号  %2\n序列号  %3")
            .arg(r.reviewNumber().isEmpty() ? "未提供评审单号" : r.reviewNumber(), r.field("生产订单号"),
                 r.field("序列号"))
            .toHtmlEscaped();
    if (role == Qt::ToolTipRole && r.hasChanges() && i.column() == 0)
        return r.id + "\n" + r.changeTitle() + "已变更，请在备注内容中处理。";
    if (role == Qt::ToolTipRole)
        return (col == "导入日期" ? localTime(r.imported) : r.field(col)).toHtmlEscaped().left(900);
    return {};
}
void Filter::apply(int category, QString search, QString person) {
    section = category;
    query = search.trimmed().toCaseFolded();
    me = person;
    invalidateFilter();
}
bool Filter::matchesPerson(const Record &r) const {
    return (person.isEmpty() || r.assignedTo(person)) && (kind.isEmpty() || r.requirement() == kind) &&
           (businessQuery.isEmpty() || r.businessManager().contains(businessQuery, Qt::CaseInsensitive) ||
            r.demand.value("申请人").toString().contains(businessQuery, Qt::CaseInsensitive));
}
bool Filter::matchesState(const Record &r, int category) const {
    if (category == 0)
        return true;
    if (category == 4)
        return r.mine(me);
    if (category == 5)
        return r.overdue();
    return r.state() == views().value(category);
}
bool Filter::filterAcceptsRow(int row, const QModelIndex &) const {
    const auto m = static_cast<const LibraryModel *>(sourceModel());
    const auto &record = m->items.at(row);
    return matchesPerson(record) && matchesType(record) && matchesState(record, section) &&
           (query.isEmpty() || m->hay.at(row).contains(query));
}
void CellStyle::paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const {
    p->save();
    auto rect = opt.rect;
    p->setClipRect(rect);
    p->setRenderHint(QPainter::Antialiasing);
    bool sel = opt.state & QStyle::State_Selected;
    const auto tint = index.data(Qt::BackgroundRole).value<QColor>();
    if (tint.isValid())
        p->fillRect(rect, sel ? QColor("#ffdf96") : tint);
    else
        p->fillRect(rect, sel ? QColor("#eaf1ff")
                              : (opt.state & QStyle::State_MouseOver ? QColor("#f6f9fe") : QColor("#ffffff")));
    if ((sel || tint.isValid()) && index.column() == 0)
        p->fillRect(rect.x(), rect.y(), 3, rect.height(), QColor(sel ? "#2b5fdd" : "#e49421"));
    p->setPen(QColor("#eaf0f6"));
    p->drawLine(rect.bottomLeft(), rect.bottomRight());
    QString text = index.data().toString().replace("\n", " "), name = index.data(Qt::UserRole + 1).toString();
    auto f = opt.font;
    f.setPixelSize(13);
    p->setFont(f);
    if (name == "指南进度") {
        bool assigned = text == "编写中", done = text == "已完成";
        QColor color(done       ? "#087958"
                     : assigned ? "#2359c6"
                                : "#a55b09"),
            bg(done       ? "#ddf6ee"
               : assigned ? "#dfebff"
                          : "#fff1d5");
        QRect box(rect.left() + 9, rect.center().y() - 12, 72, 25);
        p->setPen(Qt::NoPen);
        p->setBrush(bg);
        p->drawRoundedRect(box, 7, 7);
        p->setBrush(color);
        p->drawEllipse(QPointF(box.left() + 12, box.center().y() + 0.5), 3, 3);
        p->setPen(color);
        p->drawText(box.adjusted(10, 0, 2, 0), Qt::AlignCenter, text);
    } else {
        auto inset = rect.adjusted(11, 0, -6, 0);
        p->setPen(QColor("#253852"));
        if (name == "评审单号") {
            p->setPen(QColor("#204fbc"));
            f.setWeight(QFont::DemiBold);
            p->setFont(f);
        }
        if (name.contains("日期"))
            p->setPen(QColor("#63748e"));
        if (name == "截止日期" && index.data(Qt::UserRole + 2).toBool())
            p->setPen(QColor("#bd3c25"));
        if (text.isEmpty()) {
            text =
                name.endsWith("负责人") ? (index.data(Qt::UserRole + 3).toBool() ? "已完成" : "未指派") : "—";
            p->setPen(QColor("#8b99ac"));
        }
        if (index.data(Qt::UserRole + 3).toBool()) {
            p->setPen(QPen(QColor("#159475"), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            int x = inset.x(), y = inset.center().y();
            p->drawPolyline(QPolygon(QVector<QPoint>{{x, y}, {x + 3, y + 3}, {x + 9, y - 4}}));
            p->setPen(QColor("#116c53"));
            inset.setLeft(x + 14);
        }
        p->drawText(inset, Qt::AlignLeft | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(text, Qt::ElideRight, inset.width()));
    }
    p->restore();
}
