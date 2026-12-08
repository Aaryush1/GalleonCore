// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "MediaController.h"
#include "PagesConfig.h"
#include "ScreensaverSplitter.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>

#include <memory>

namespace galleon {
class StreamDeck;
}

namespace galleond {

// The animated screensaver: after a time without use, a vertical video is
// played over the screen and the 12 keys (see ScreensaverSplitter), and any key,
// dial or (unless allowed) a track starting brings the normal screen back.
//
// The video is decoded by FFmpeg into raw frames on a pipe, so no video
// library is linked and the decoder runs in its own process. FFmpeg is started
// like the thumbnail maker does: no shell, lowest priority, only the `file`
// protocol, no audio or subtitles; the file must be a regular file with a
// known video extension. Frames that arrive faster than they can be sent are
// dropped, newest kept: the picture never lags.
class ScreensaverController : public QObject
{
    Q_OBJECT

public:
    // The readable video file that `configured` names: "~/" is the home folder, a relative
    // name is looked up in `baseFolder`; empty when it is not a plain video file of a sane size.
    //
    // A video that was supplied by another installation of GalleonCore (a path that ends in
    // ".../share/galleoncore/screensavers/<file>", as the Setup, the MSIX package or a move of the
    // install folder leave in the pages file) and that is gone is looked up by its file name in
    // `bundledFolder`, the screensavers of the running installation. Nothing else is ever
    // substituted: another folder, another kind of path or a file that is not there stays empty.
    [[nodiscard]] static QString resolveVideoPath(const QString &configured, const QString &baseFolder,
                                                  const QString &bundledFolder = bundledVideoFolder());
    // The screensavers supplied with the running installation (`../share/galleoncore/screensavers`).
    [[nodiscard]] static QString bundledVideoFolder();

    // `deck` and `media` are not owned and must outlive the controller.
    // `media` may be null (then nothing prevents the screensaver).
    ScreensaverController(galleon::StreamDeck *deck, MediaController *media, QObject *parent = nullptr);
    ~ScreensaverController() override;

    // `baseFolder` resolves a relative video path (the pages file's folder).
    // Applies at once: a running screensaver is stopped, the idle time restarts.
    void setConfig(const ScreensaverConfig &config, const QString &baseFolder);

    [[nodiscard]] bool isActive() const { return m_active; }

    // Bosun's "Test" button: shows this video of the list on the module now, for TestDurationMs at most. Any key or
    // dial, a game, or a new configuration ends it like the screensaver; a track playing does not (it was asked for).
    // `requested` is the video as the list writes it (or its full path). False, and nothing shown, when the module is
    // not available, a game keeps it awake, the screensaver already runs, or the video is not one of the list or not readable.
    // The idle delay and the order the videos take turns in are left as they were.
    bool test(const QString &requested);
    [[nodiscard]] bool isTesting() const { return m_testing; }
    static constexpr int TestDurationMs = 30000;
    // The readable video of `config` that `requested` names (as written, or its full path); empty when it names none.
    [[nodiscard]] static QString videoOfList(const ScreensaverConfig &config, const QString &baseFolder, const QString &requested);

    // Something was used (a key, a dial): restarts the idle time; wakes the
    // module if the screensaver runs.
    void notifyActivity();
    // A live game keeps the module awake; releasing restarts the full idle delay.
    void setInhibited(bool inhibited);
    [[nodiscard]] bool isInhibited() const { return m_inhibited; }

    // For the tests.
    void setFfmpegProgram(const QString &program) { m_program = program; }
    void setTestDurationMs(int ms) { m_testTimer.setInterval(ms); }
    void setIdleTimeoutMs(int ms) { m_idleOverrideMs = ms; restartIdleTimer(); }

Q_SIGNALS:
    // True when the screensaver starts, false when it ends: the other
    // controllers stop drawing and draw again.
    void activeChanged(bool active);
    // The picture that was just shown on the module (RGB888 of the whole canvas), for whoever follows it: the keyboard (Wiring.cpp). The bytes are shared, not copied.
    void frameShown(const QByteArray &rgb, int width, int height);

private:
    void onIdle();
    // True when a decoder was launched (it may already be running, or still starting).
    bool start(const QString &forcedVideo = {});
    void stop(bool wait = true);
    void restartIdleTimer();
    void onReadyRead();
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void onStarted();
    void onStartFailed(const QString &reason);
    void abandonStart(bool giveUp);
    [[nodiscard]] bool isStarting() const { return m_process && !m_active; }
    // What the other controllers were last told: active, or a restart that has not announced its end.
    [[nodiscard]] bool announcedActive() const { return m_active || m_restarting; }
    void showFrame(const QByteArray &rgb);
    [[nodiscard]] QString resolveVideo(const QString &configured) const { return resolveVideoPath(configured, m_baseFolder); }
    void wake();
    void endTest();

    galleon::StreamDeck *m_deck;
    MediaController *m_media;
    ScreensaverConfig m_config;
    QString m_baseFolder;
    QString m_program = QStringLiteral("ffmpeg");
    std::unique_ptr<ScreensaverSplitter> m_splitter;
    QTimer m_idle;
    // Ownership: m_process is a child of this controller. It is "starting" from start() until
    // QProcess::started (then m_active), a failure, this timer or an input cancels it. Nothing
    // waits for it: the device loop also runs the host keep-alive.
    QTimer m_startTimeout;
    int m_idleOverrideMs = 0;
    QProcess *m_process = nullptr;
    QByteArray m_buffer;
    qint64 m_frameBytes = 0;
    bool m_active = false;
    bool m_restarting = false; // the decoder stopped while active and a new one is starting: still "on" for the others
    bool m_inhibited = false;
    bool m_testing = false; // shown by test(): bounded by m_testTimer, not announced to the idle logic
    QTimer m_testTimer;
    QElapsedTimer m_sinceShown; // since the last frame was sent
    qint64 m_lastCostMs = 0;    // what sending it took
    int m_next = 0; // the video shown at the next start: they take turns
    QString m_playing;
    int m_restarts = 0;
    int m_sendFailures = 0;
    bool m_giveUp = false; // started and failed: not again until the next input
};

} // namespace galleond
