#pragma once
#include <QtNetwork>

// 测试服务仅在回环地址监听，等完整的 POST 请求到达后再返回结果。
template <typename Handler> void serveMock(QTcpServer &server, Handler handle) {
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server, handle] {
        auto socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [handle, socket] {
            QByteArray packet = socket->property("p").toByteArray() + socket->readAll();
            socket->setProperty("p", packet);
            auto pivot = packet.indexOf("\r\n\r\n");
            if (pivot < 0)
                return;
            auto head = packet.left(pivot), body = packet.mid(pivot + 4);
            auto n = QRegularExpression("content-length: (\\d+)")
                         .match(QString::fromLatin1(head.toLower()))
                         .captured(1)
                         .toInt();
            if (body.size() < n)
                return;
            auto path = head.split(' ').at(1).split('?').first();
            QByteArray response = "{}", cookie;
            int http = 200;
            handle(path, head, body, response, cookie, http);
            socket->write("HTTP/1.1 " + QByteArray::number(http) +
                          " Test\r\nContent-Type: application/json\r\n" + cookie +
                          "Connection: close\r\nContent-Length: " + QByteArray::number(response.size()) +
                          "\r\n\r\n" + response);
            socket->disconnectFromHost();
        });
    });
}
