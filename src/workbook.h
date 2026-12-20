#pragma once
#include "review.h"

enum class Sheet { Auto, Orders, Production };
struct Workbook {
    struct Row {
        int number;
        Record record;
    };
    QList<Row> rows;
    QStringList issues;
    static constexpr qsizetype maxBytes = 32 * 1024 * 1024;
    static QString contentProblem(const QByteArray &bytes);
    static Workbook fromCells(const QString &text);
    static Workbook read(const QByteArray &bytes, Sheet source);
};
