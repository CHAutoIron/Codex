#include "analysis.h"
#include "window.h"

void Window::showAnalysis() {
    if (!requireAdmin())
        return;
    QDialog dialog(this);
    dialog.setWindowTitle("负责人工作分析");
    dialog.resize(QSize(1140, 630).boundedTo(screen()->availableGeometry().size() - QSize(30, 65)));
    auto layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(22, 20, 22, 16);
    layout->setSpacing(14);
    auto header = new QHBoxLayout;
    header->addWidget(label("负责人工作分析", "heading"));
    header->addStretch();
    auto owner = new QComboBox;
    owner->setObjectName("analysisOwner");
    owner->setMinimumWidth(146);
    owner->addItem("全部负责人", QString());
    auto names = engineers.names();
    for (const auto &r : std::as_const(workspaceRows))
        names << ownersOf(r.electric) << ownersOf(r.mechanical);
    names.removeDuplicates();
    names.sort();
    for (const auto &name : std::as_const(names))
        owner->addItem(name, name);
    auto kind = new QComboBox;
    kind->setObjectName("analysisKind");
    kind->setMinimumWidth(100);
    kind->addItem("全部", QString());
    for (const QString &name : {QString("绕线"), QString("性能")})
        kind->addItem(name, name);
    header->addWidget(label("负责人", "muted"));
    header->addWidget(owner);
    header->addSpacing(12);
    header->addWidget(label("需求类型", "muted"));
    header->addWidget(kind);
    layout->addLayout(header);

    auto cards = new QHBoxLayout;
    auto metric = [&](const QString &title, const QString &key) {
        auto frame = new QFrame;
        frame->setStyleSheet(
            "QFrame#summaryCard{background:#f2f6fe;border:1px solid #dbe6fa;border-radius:10px;}");
        frame->setObjectName("summaryCard");
        auto block = new QVBoxLayout(frame);
        block->setContentsMargins(14, 12, 14, 12);
        auto amount = label("", key);
        amount->setStyleSheet("font-size:18px;font-weight:700;color:#244c9c;");
        block->addWidget(label(title, "muted"));
        block->addWidget(amount);
        cards->addWidget(frame, 1);
        return amount;
    };
    auto orderRate = metric("订单延期率", "orderRate");
    auto totalRate = metric("总延期率", "totalRate");
    auto orderValue = metric("订单金额（元）", "orderAmount");
    auto totalValue = metric("总金额（元）", "totalAmount");
    layout->addLayout(cards);

    auto coverage = label("", "muted");
    coverage->setTextFormat(Qt::PlainText);
    coverage->setWordWrap(true);
    layout->addWidget(coverage);
    auto table = new QTableWidget(0, 9);
    table->setObjectName("analysisTable");
    table->setHorizontalHeaderLabels({"负责人", "订单数", "指南数", "订单延期率", "总延期率", "订单金额（元）",
                                      "总金额（元）", "结构预计小时", "电气预计小时"});
    if (dialog.width() < 940)
        table->setStyleSheet("QHeaderView::section{padding:9px 3px;font-size:12px;}");
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(40);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setShowGrid(false);
    table->setAlternatingRowColors(true);
    table->horizontalHeader()->setMinimumSectionSize(68);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    layout->addWidget(table, 1);
    auto help = label(
        "订单仅含从建单明细导入的记录，指南数包含全部指南。个人按本人负责的专业判断，团队按每条指南判断。\n"
        "延期率 = 延期数 ÷ "
        "可判定数。逾期未完成也计延期。未到期且未完成、缺少截止日期或完成时间的记录不进入分母。\n"
        "金额在各自范围内按评审单号去重，多人参与时各人均计入，团队只计一次。未提供有效金额或没有可判定记录时显"
        "示“—”。",
        "muted");
    help->setWordWrap(true);
    layout->addWidget(help);
    auto close = button("关闭", "", "accent");
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    layout->addWidget(close, 0, Qt::AlignRight);

    WorkAnalysis::Report report;
    auto show = [&] {
        const QString selected = owner->currentData().toString();
        const auto totals = selected.isEmpty() ? report.team : report.people.value(selected);
        orderRate->setText(totals.orders.rate());
        totalRate->setText(totals.all.rate());
        orderValue->setText(totals.orders.amount());
        totalValue->setText(totals.all.amount());
        const auto &all = totals.all;
        coverage->setText(QString("%1　订单 %2 条　全部指南 %3 条　可判定 %4 条　未到期 %5 条　时间不全 %6 "
                                  "条　有效金额 %7 笔　金额异常 %8 条")
                              .arg(selected.isEmpty() ? "团队汇总" : selected)
                              .arg(totals.orders.count)
                              .arg(all.count)
                              .arg(all.evaluated)
                              .arg(all.count - all.evaluated - all.unknown)
                              .arg(all.unknown)
                              .arg(all.priced)
                              .arg(all.invalidAmounts));
        table->setRowCount(0);
        auto row = [&](const QString &name, const WorkAnalysis::Summary &data, bool team) {
            const auto &o = data.orders, &a = data.all;
            QStringList cells{name,
                              QString::number(o.count),
                              QString::number(a.count),
                              o.rate(),
                              a.rate(),
                              o.amount(),
                              a.amount(),
                              QString::number(a.structural, 'f', 2),
                              QString::number(a.electrical, 'f', 2)};
            auto at = table->rowCount();
            table->insertRow(at);
            for (int i = 0; i < cells.size(); ++i) {
                auto cell = new QTableWidgetItem(cells.at(i));
                cell->setTextAlignment(Qt::AlignCenter);
                if (team) {
                    cell->setBackground(QColor("#e9f1ff"));
                    cell->setForeground(QColor("#224b9c"));
                } else if ((i == 3 && o.late) || (i == 4 && a.late))
                    cell->setForeground(QColor("#ad411f"));
                table->setItem(at, i, cell);
            }
        };
        if (selected.isEmpty()) {
            row("团队汇总", report.team, true);
            for (auto it = report.people.cbegin(); it != report.people.cend(); ++it)
                row(it.key(), it.value(), false);
        } else
            row(selected, totals, false);
    };
    auto recalculate = [&] {
        report = WorkAnalysis::calculate(workspaceRows, kind->currentData().toString(), QDate::currentDate());
        show();
    };
    connect(kind, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, recalculate);
    connect(owner, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, show);
    recalculate();
    dialog.exec();
}
