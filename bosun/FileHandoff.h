// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QLocalServer>
#include <QObject>
#include <QString>

#include <optional>

namespace bosun {

// A file given to Bosun while a Bosun is already open (a double click on a `.keys-fx` or `.gctheme` file): the new program hands the file NAME to the one that runs and quits, so that
// there is only one window. What travels is the path of the file and nothing else; the receiving Bosun reads and checks the file itself (KeysFxStore::offerFile) and asks
// before it imports anything. The channel is a local socket of the current user only (per-user pipe on Windows, a socket the user alone can use on Linux): no network.
//
// The message is UNTRUSTED (any program of the same user can write to the socket): it must be exactly the header line and one line holding an absolute path that ends in
// `.keys-fx` or `.gctheme`, of at most MaxHandoffPathBytes bytes of valid UTF-8 with no control character. Anything else is dropped without an answer that says why. The server keeps no
// queue: a message is handled when it arrives, and at most MaxHandoffConnections are open at once, each for at most HandoffReadMs.

inline constexpr int MaxHandoffPathBytes = 4096;
inline constexpr int MaxHandoffConnections = 4;
inline constexpr int HandoffReadMs = 2000;

// The message that hands `path` over: `GALLEON-BOSUN-OPEN 1\n<path as UTF-8>\n`. Pure.
[[nodiscard]] QByteArray handoffMessage(const QString &path);
// The path a message holds, or nothing when the message is not exactly what handoffMessage makes (or the path is not acceptable). Pure.
[[nodiscard]] std::optional<QString> pathFromHandoff(const QByteArray &message);
// Whether a path is acceptable for a hand-over: absolute, ends in `.keys-fx` or `.gctheme` (any case) with something before it, no control character. Pure.
[[nodiscard]] bool isHandoffPath(const QString &path);
// The name of the local socket of this user's Bosun: the same for every Bosun of the user, different for every user. `userKey` is something that names the user (their
// home folder); a name made from it never holds a path separator. Pure.
[[nodiscard]] QString handoffServerName(const QString &userKey);

// The Bosun that runs listens here. fileReceived says a path that passed pathFromHandoff; what it names is not looked at.
class FileHandoffServer : public QObject
{
    Q_OBJECT

public:
    explicit FileHandoffServer(QObject *parent = nullptr);

    // Starts listening on `name`, unless a Bosun already answers on it (false then: that one keeps the name). A socket left behind by a Bosun that crashed, which nobody
    // answers on, is replaced. False too when the system refuses.
    [[nodiscard]] bool listen(const QString &name);

Q_SIGNALS:
    void fileReceived(const QString &path);

private:
    void accept();

    QLocalServer m_server;
    int m_open = 0;
};

// Hands `path` to the Bosun that listens on `name` and waits (at most `timeoutMs` for each step) for its "ok". False when nobody answers or the answer is not "ok": the
// caller then runs by itself.
[[nodiscard]] bool handOffToRunningBosun(const QString &name, const QString &path, int timeoutMs);

} // namespace bosun
