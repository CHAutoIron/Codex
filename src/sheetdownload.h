#pragma once
#include "workbook.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSslCertificate>
#include <functional>

namespace SheetDownload {
QString fileName(Sheet source);
QString certificateDetails(const QSslCertificate &certificate);
void inspectCertificate(QObject *parent, std::function<void(QString)> done);
QString normalize(QString input);
QString addressProblem(Sheet source, const QString &input, const QString &other);
bool validCertificateName(QString name);
QString certificateNameFor(const QString &address, QString name);
QNetworkReply *get(QNetworkAccessManager &manager, const QString &address, const QString &certificateName = {});
QString responseProblem(int status, QNetworkReply::NetworkError error, const QByteArray &data,
                        const QString &tls = {});
QString finish(QNetworkReply *reply, QByteArray &data);
} // namespace SheetDownload
