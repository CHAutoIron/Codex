#include "notification.h"

QString GuideNotice::title() const {
    if (upgradeReminder)
        return change + "变更 · " + (productionNumber.isEmpty() ? reviewId : productionNumber);
    switch (reopened ? ReviewType::New : reviewType(reviewId)) {
    case ReviewType::Upgrade:
        return "指南升级任务 · " + reviewId;
    case ReviewType::Production:
        return "生产问题升级 · " + (productionNumber.isEmpty() ? reviewId : productionNumber);
    default:
        return "指南编写任务 · " + reviewId;
    }
}

QString GuideNotice::content() const {
    if (upgradeReminder)
        return QString("评审单 %1 的%4已变更，请按最新意见升级%2指南。截止日期：%3。")
            .arg(productionNumber.isEmpty() ? reviewId : productionNumber, roles,
                 due.isEmpty() ? "未设置" : due, change);
    auto type = reopened ? ReviewType::New : reviewType(reviewId);
    auto action = type == ReviewType::Upgrade      ? "请升级评审单"
                  : type == ReviewType::Production ? "请升级生产任务"
                                                   : "请编写评审单";
    const auto mark = productionNumber.isEmpty() ? reviewId : productionNumber;
    return QString(action) +
           QString(" %1 的%2指南。截止日期：%3。").arg(mark, roles, due.isEmpty() ? "未设置" : due);
}

QList<GuideNotice> GuideNotice::pending(const Record &r, bool upgradeReminder) {
    QList<GuideNotice> notices;
    QStringList people = ownersOf(r.electric) + ownersOf(r.mechanical);
    people.removeDuplicates();
    // 评审变更需通知全部已指派人员，包括已勾选完成但尚未下发的指南。
    auto work = r;
    if (upgradeReminder)
        work.eDone = work.mDone = false;
    for (const auto &person : people) {
        const int tasks = work.pendingFor(person);
        if (tasks) {
            QString roles = tasks == 3 ? "电气、结构" : tasks == 1 ? "电气" : "结构";
            notices.append({person, roles, r.id, r.due, r.changeTitle(), upgradeReminder, r.reopened,
                            r.category() == ReviewType::Production ? r.reviewNumber() : QString()});
        }
    }
    return notices;
}
