#pragma once

// Minimal scripted HTTP server for Jellyfin client tests (Sung's
// jellyfin_protocol_test pattern): queue responses FIFO, record every
// request's path + Authorization header, one connection per request.

#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

class FakeServer : public QObject {
public:
    explicit FakeServer(QObject *parent = nullptr)
        : QObject(parent)
    {
        connect(&m_server, &QTcpServer::newConnection, this, &FakeServer::onNewConnection);
        m_server.listen();
    }

    QString baseUrl() const
    {
        return QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort());
    }

    // Queue a JSON response for the next request.
    void enqueue(int httpStatus, const QByteArray &jsonBody)
    {
        m_queued.append({httpStatus, jsonBody});
    }

    QList<QPair<QString, QByteArray>> requests() const { return m_requests; }

    // Hold the NEXT request's response for ms — simulates a slow/hung server
    // round-trip. One-shot.
    void setNextDelay(int ms) { m_nextDelay = ms; }

private:
    struct Response {
        int status = 200;
        QByteArray body;
    };

    void onNewConnection()
    {
        while (m_server.hasPendingConnections()) {
            auto *socket = m_server.nextPendingConnection();
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                QByteArray &buffer = m_buffers[socket];
                buffer += socket->readAll();
                if (!requestComplete(socket, buffer)) {
                    return;
                }
                // handleRequest drops the buffer entry — do not touch the
                // reference afterwards (it would be use-after-free).
                handleRequest(socket, buffer);
            });
        }
    }

    static bool requestComplete(QTcpSocket *socket, const QByteArray &buffer)
    {
        const int headerEnd = buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0) {
            return false;
        }
        const QByteArray headers = buffer.left(headerEnd);
        int contentLength = 0;
        const QList<QByteArray> lines = headers.split('\n');
        for (const QByteArray &line : lines) {
            if (line.startsWith("Content-Length:")) {
                contentLength = line.mid(15).trimmed().toInt();
            }
        }
        const QByteArray body = buffer.mid(headerEnd + 4);
        return body.size() >= contentLength;
    }

    void handleRequest(QTcpSocket *socket, const QByteArray &buffer)
    {
        const int headerEnd = buffer.indexOf("\r\n\r\n");
        const QByteArray headers = buffer.left(headerEnd);

        const QByteArray requestLine = headers.split('\n').value(0);
        const QList<QByteArray> parts = requestLine.split(' ');
        // Full path + query string — tests route on IncludeItemTypes etc.
        const QString path = QUrl(QString::fromUtf8(parts.value(1))).toString();

        if (m_nextDelay > 0) {
            const int delay = m_nextDelay;
            m_nextDelay = 0;
            const QByteArray requestCopy = buffer;
            QTimer::singleShot(delay, this, [this, socket, requestCopy] {
                respond(socket, requestCopy);
            });
            return;
        }
        respond(socket, buffer);
    }

    void respond(QTcpSocket *socket, const QByteArray &buffer)
    {
        const int headerEnd = buffer.indexOf("\r\n\r\n");
        const QByteArray headers = buffer.left(headerEnd);

        const QByteArray requestLine = headers.split('\n').value(0);
        const QList<QByteArray> parts = requestLine.split(' ');
        const QString path = QUrl(QString::fromUtf8(parts.value(1))).toString();

        QByteArray auth;
        const QList<QByteArray> lines = headers.split('\n');
        for (const QByteArray &line : lines) {
            if (line.startsWith("Authorization:")) {
                auth = line.mid(14).trimmed();
            }
        }
        m_requests.append({path, auth});

        Response response;
        if (!m_queued.isEmpty()) {
            response = m_queued.takeFirst();
        } else {
            response = {404, QByteArrayLiteral("{\"error\":\"unexpected request\"}")};
        }

        QByteArray body = response.body;
        QByteArray head = "HTTP/1.1 " + QByteArray::number(response.status) + " OK\r\n"
                          "Content-Type: application/json\r\n"
                          "Content-Length: " + QByteArray::number(body.size()) + "\r\n"
                          "Connection: close\r\n\r\n";
        socket->write(head + body);
        socket->disconnectFromHost();
        m_buffers.remove(socket);
    }

    QTcpServer m_server;
    QList<Response> m_queued;
    QList<QPair<QString, QByteArray>> m_requests;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    int m_nextDelay = 0;
};
