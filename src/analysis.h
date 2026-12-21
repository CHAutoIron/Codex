#pragma once
#include "review.h"

namespace WorkAnalysis {
struct Totals {
    int count = 0, late = 0, evaluated = 0, unknown = 0, priced = 0, invalidAmounts = 0;
    qint64 cents = 0;
    double electrical = 0, structural = 0;
    QString rate() const;
    QString amount() const;
};
struct Summary {
    Totals orders, all;
};
struct Report {
    Summary team;
    QMap<QString, Summary> people;
};
// One guide can belong to multiple engineers. Recompute the team independently of person rows.
Report calculate(const QList<Record> &records, const QString &kind, QDate today);
} // namespace WorkAnalysis
