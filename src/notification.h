#pragma once
#include "review.h"

struct GuideNotice {
    QString person, roles, reviewId, due, change;
    bool upgradeReminder = false;
    bool reopened = false;
    QString productionNumber;
    QString title() const;
    QString content() const;
    static QList<GuideNotice> pending(const Record &record, bool upgradeReminder = false);
};
