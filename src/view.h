#pragma once
#include "review.h"
#include <QtWidgets>

QIcon glyph(QString key, QString color = "#43536b");
QIcon brand();
void theme(QApplication &app);
QPushButton *button(QString title, QString icon = {}, QString style = {});
QLabel *label(QString text, QString name = {});
QString html(QString s);
QStringList views();
class LibraryModel final : public QAbstractTableModel {
  public:
    QList<Record> items;
    QStringList cols;
    QStringList hay;
    int rowCount(const QModelIndex &parent = {}) const override {
        return parent.isValid() ? 0 : int(items.size());
    }
    int columnCount(const QModelIndex &parent = {}) const override {
        return parent.isValid() ? 0 : int(cols.size());
    }
    QVariant data(const QModelIndex &i, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    void replace(QList<Record> next, QStringList columns);
};
class Filter final : public QSortFilterProxyModel {
  public:
    QString query, me, person, businessQuery, kind;
    bool matchesType(const Record &r) const {
        return type == ReviewType::All || type == r.category() ||
               (type == ReviewType::Changed && r.hasChanges());
    }
    bool matchesPerson(const Record &r) const;
    ReviewType type = ReviewType::All;
    int section = 0;
    void apply(int category, QString search, QString person);
    bool matchesState(const Record &r, int category) const;
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;
};
class CellStyle final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};
