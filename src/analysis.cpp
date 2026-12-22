#include "analysis.h"
#include <optional>

namespace WorkAnalysis {
namespace {
enum class Outcome { OnTime, Late, Pending, Unknown };

Outcome outcome(const Record &r, bool electric, bool mechanical, QDate today) {
    const auto deadline = QDate::fromString(r.due, Qt::ISODate);
    if (!deadline.isValid())
        return Outcome::Unknown;
    bool unknown = false, pending = false, late = false;
    auto consider = [&](bool done, const QString &finished) {
        if (!done) {
            late |= today > deadline;
            pending = true;
            return;
        }
        const auto date = QDateTime::fromString(finished, Qt::ISODate).toLocalTime().date();
        if (!date.isValid())
            unknown = true;
        else
            late |= date > deadline;
    };
    if (electric)
        consider(r.eDone, r.electricFinished);
    if (mechanical)
        consider(r.mDone, r.mechanicalFinished);
    if (late)
        return Outcome::Late;
    if (unknown || (!electric && !mechanical))
        return Outcome::Unknown;
    return pending ? Outcome::Pending : Outcome::OnTime;
}

std::optional<qint64> money(QString text) {
    static const QRegularExpression currency(
        R"(^[¥￥]?\s*([+-]?(?:\d{1,3}(?:,\d{3})+|\d+)(?:\.\d+)?)(?:\s*元)?$)");
    auto match = currency.match(text.trimmed().replace("，", ","));
    bool ok = false;
    double value = match.captured(1).remove(',').toDouble(&ok);
    if (!ok || !qIsFinite(value) || qAbs(value) > 99999999999.99)
        return {};
    return qRound64(value * 100);
}

struct Accumulator {
    Summary result;
    QSet<QString> orderKeys, allKeys;
    void add(const Record &r, const QString &key, const QString &price, bool e, bool m, QDate today) {
        auto state = outcome(r, e, m, today);
        auto accumulate = [&](Totals &t, QSet<QString> &seen) {
            ++t.count;
            t.late += state == Outcome::Late;
            t.evaluated += state == Outcome::OnTime || state == Outcome::Late;
            t.unknown += state == Outcome::Unknown;
            if (e)
                t.electrical += r.plan.electricHours;
            if (m)
                t.structural += r.plan.mechanicalHours;
            if (price.isEmpty() || seen.contains(key))
                return;
            if (auto cents = money(price)) {
                seen.insert(key);
                ++t.priced;
                t.cents += *cents;
            } else
                ++t.invalidAmounts;
        };
        if (r.fromOrders)
            accumulate(result.orders, orderKeys);
        accumulate(result.all, allKeys);
    }
};
} // namespace

QString Totals::rate() const {
    if (!evaluated)
        return "—";
    return QString("%1%  (%2/%3)").arg(100.0 * late / evaluated, 0, 'f', 1).arg(late).arg(evaluated);
}
QString Totals::amount() const {
    return priced ? QLocale(QLocale::Chinese, QLocale::China).toString(cents / 100.0, 'f', 2) : QString("—");
}

Report calculate(const QList<Record> &records, const QString &kind, QDate today) {
    Accumulator team;
    QMap<QString, Accumulator> members;
    // Prefer the imported order when a production issue also carries an amount for its review.
    for (bool orders : {true, false}) {
        for (const auto &r : records) {
            if (r.fromOrders != orders || (!kind.isEmpty() && r.requirement() != kind))
                continue;
            const auto key = r.reviewNumber().isEmpty() ? r.id : r.reviewNumber();
            const auto price = r.field("订单金额").trimmed();
            const auto electrical = ownersOf(r.electric), structural = ownersOf(r.mechanical);
            auto people = electrical + structural;
            people.removeDuplicates();
            team.add(r, key, price, !electrical.isEmpty() || !r.electricFinished.isEmpty(),
                     !structural.isEmpty() || !r.mechanicalFinished.isEmpty(), today);
            for (const auto &name : std::as_const(people))
                members[name].add(r, key, price, electrical.contains(name), structural.contains(name), today);
        }
    }
    Report report;
    report.team = team.result;
    for (auto it = members.cbegin(); it != members.cend(); ++it)
        report.people.insert(it.key(), it.value().result);
    return report;
}
} // namespace WorkAnalysis
