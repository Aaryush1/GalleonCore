// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "FileHandoff.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QLocalSocket>
#include <QStringDecoder>
#include <QTimer>

#include <algorithm>

namespace bosun {

namespace {

QByteArray header()
{
    return QByteArrayLiteral("GALLEON-BOSUN-OPEN 1\n");
}
QByteArray accepted()
{
    return QByteArrayLiteral("ok\n");
}
QByteArray refused()
{
    return QByteArrayLiteral("no\n");
}
constexpr qsizetype MaxMessageBytes = 21 + MaxHandoffPathBytes + 1;
constexpr const char *ReceivedProperty = "handoffReceived"; // the bytes of a connection so far, kept on the socket that owns them

bool hasControlCharacter(const QString &text)
{
    return std::ranges::any_of(text, [](const QChar character) { return character.unicode() < 0x20 || character.unicode() == 0x7f; });
}

} // namespace

bool isHandoffPath(const QString &path)
{
    const auto named = [&path](const QString &extension) {
        return QFileInfo(path).fileName().size() > extension.size() && path.endsWith(extension, Qt::CaseInsensitive);
    };
    return QDir::isAbsolutePath(path) && (named(QStringLiteral(".keys-fx")) || named(QStringLiteral(".gctheme"))) && !hasControlCharacter(path);
}

QByteArray handoffMessage(const QString &path)
{
    return header() + path.toUtf8() + '\n';
}

std::optional<QString> pathFromHandoff(const QByteArray &message)
{
    if (message.size() > MaxMessageBytes || !message.startsWith(header()) || !message.endsWith('\n'))
        return std::nullopt;
    const QByteArray line = message.mid(header().size(), message.size() - header().size() - 1);
    if (line.isEmpty() || line.size() > MaxHandoffPathBytes || line.contains('\n'))
        return std::nullopt;
    QStringDecoder decoder(QStringDecoder::Utf8);
    QString path = decoder.decode(line);
    if (decoder.hasError() || !isHandoffPath(path))
        return std::nullopt;
    return path;
}

QString handoffServerName(const QString &userKey)
{
    const QByteArray digest = QCryptographicHash::hash(userKey.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QStringLiteral("galleon-bosun-open-") + QString::fromLatin1(digest.left(24));
}

FileHandoffServer::FileHandoffServer(QObject *parent) : QObject(parent)
{
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, &FileHandoffServer::accept);
}

bool FileHandoffServer::listen(const QString &name)
{
    // Asked first: on Linux listen() would replace the socket file of a Bosun that runs, and take its name from it. Only a name nobody answers on is taken, which also
    // clears the socket file a crash leaves behind.
    QLocalSocket probe;
    probe.connectToServer(name);
    if (probe.waitForConnected(HandoffReadMs)) {
        probe.abort();
        return false;
    }
    QLocalServer::removeServer(name);
    return m_server.listen(name);
}

void FileHandoffServer::accept()
{
    while (m_server.hasPendingConnections()) {
        QLocalSocket *socket = m_server.nextPendingConnection();
        if (m_open >= MaxHandoffConnections) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        ++m_open;
        const auto finish = [socket](const QByteArray &answer) {
            if (socket->state() == QLocalSocket::ConnectedState) {
                socket->write(answer);
                socket->flush();
            }
            socket->disconnectFromServer();
        };
        connect(socket, &QLocalSocket::readyRead, socket, [this, socket, finish] {
            QByteArray received = socket->property(ReceivedProperty).toByteArray();
            received += socket->read(MaxMessageBytes + 1 - received.size());
            if (received.size() > MaxMessageBytes) {
                finish(refused());
                return;
            }
            socket->setProperty(ReceivedProperty, received);
            if (!received.endsWith('\n') || received.count('\n') < 2)
                return; // the rest has not come yet
            const auto path = pathFromHandoff(received);
            socket->setProperty(ReceivedProperty, QByteArray());
            finish(path ? accepted() : refused());
            if (path)
                Q_EMIT fileReceived(*path);
        });
        // The socket is a child of the server and the context of these connections: it goes with the server, and nothing runs after that.
        connect(socket, &QLocalSocket::disconnected, socket, [this, socket] {
            --m_open;
            socket->deleteLater();
        });
        QTimer::singleShot(HandoffReadMs, socket, [socket] {
            if (socket->state() != QLocalSocket::UnconnectedState)
                socket->abort(); // a connection that says nothing is closed
        });
    }
}

bool handOffToRunningBosun(const QString &name, const QString &path, int timeoutMs)
{
    if (!isHandoffPath(path))
        return false;
    QLocalSocket socket;
    socket.connectToServer(name);
    if (!socket.waitForConnected(timeoutMs))
        return false;
    socket.write(handoffMessage(path));
    if (!socket.waitForBytesWritten(timeoutMs) || !socket.waitForReadyRead(timeoutMs))
        return false;
    const bool said = socket.readAll() == accepted();
    socket.disconnectFromServer();
    return said;
}

} // namespace bosun
