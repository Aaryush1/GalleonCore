// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "CoverLoader.h"
#include "HomeWidgets.h"
#include "MediaController.h"
#include "PagesConfig.h"
#include "VideoThumbnails.h"
#include "WallpaperCatalog.h"

#include <galleon/keyboard/GameKeys.h>

#include <QObject>
#include <functional>
#include <optional>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

namespace galleon {
class StreamDeck;
}

namespace galleond {

class ScreenRenderer;

// Keeps the Galleon's screen showing a wallpaper with the time, redrawn every
// minute, or, while a player is playing (as the pages file allows), the track
// with its cover and timeline, redrawn every second. Exposed on D-Bus as org.galleoncore.Deck (the slots below) and to
// the preview window (the properties).
//
// Only a name from the catalog is ever accepted: D-Bus callers cannot make
// galleond open an arbitrary file.
class ScreenController : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.galleoncore.Deck")
    Q_PROPERTY(QString wallpaper READ wallpaper NOTIFY wallpaperChanged)
    Q_PROPERTY(bool deckAvailable READ deckAvailable NOTIFY deckAvailableChanged)
    Q_PROPERTY(QVariantList wallpapers READ wallpapers CONSTANT)
    Q_PROPERTY(QUrl widgetUrl READ widgetUrl CONSTANT)
    Q_PROPERTY(bool gameActive READ gameActive NOTIFY gameActiveChanged)
    Q_PROPERTY(QObject* homeWidgets READ homeWidgets CONSTANT)

public:
    // `deck`, `renderer`, `media` and `nowPlayingRenderer` are not owned and
    // must outlive the controller. `deck` may be null: there is then no module
    // (galleond --keyboard-only). The controller never looks for one, never draws,
    // and refuses SetWallpaper and ClearWallpaper without saving anything.
    // `media` and `nowPlayingRenderer` may be null (no track screen).
    ScreenController(galleon::StreamDeck *deck,
                     ScreenRenderer *renderer,
                     WallpaperCatalog catalog,
                     QString widgetFile,
                     MediaController *media = nullptr,
                     ScreenRenderer *nowPlayingRenderer = nullptr,
                     VideoThumbnails *thumbnails = nullptr,
                     QObject *parent = nullptr);

    // The line along the top of the screen: the theme's name and colour
    // (0xRRGGBB). An empty name removes it.
    void setTheme(const QString &name, std::uint32_t rgb, bool choosing = false);

    // The line along the bottom edge (0xRRGGBB), and whether the wallpaper is
    // being chosen: then the wallpaper is shown even while a track plays.
    void setBottomBar(std::uint32_t rgb, bool choosingWallpaper);

    // Shows the wallpaper `steps` places further in the catalog (negative:
    // back), wrapping around. Remembered like any choice.
    void stepWallpaper(int steps);

    // While suspended (the screensaver runs) nothing is drawn; leaving it
    // draws the screen again.
    void setSuspended(bool suspended);

    // The seconds left of the validation of the wallpaper choice, shown in a circle (0: none).
    void setCountdown(int secondsLeft);

    // How long the chosen wallpaper stays on the screen, before a playing track
    // takes it back: after choosing a wallpaper, and at start. For the tests.
    void setWallpaperHoldMs(int ms) { m_holdTimer.setInterval(ms); }

    // How often a missing module is looked for again. For the tests (5 s otherwise).
    void setDeckCheckIntervalMs(int ms) { m_deckTimer.setInterval(ms); }

    // When to show the track, and whether covers may be downloaded.
    void setScreenConfig(const ScreenConfig &config);

    [[nodiscard]] QString wallpaper() const { return m_wallpaper; }
    [[nodiscard]] bool deckAvailable() const;
    [[nodiscard]] QVariantList wallpapers() const;
    [[nodiscard]] bool gameActive() const { return m_homeWidgets.gameState().value(QStringLiteral("active")).toBool(); }
    QObject *homeWidgets() { return &m_homeWidgets; }
    // The keys the person chose for the game that is running now (HomeWidgets::gameKeysFor), nullopt when no game runs or it has none. Pure data, read-only.
    [[nodiscard]] std::optional<galleon::keyboard::GameKeys> gameKeysWanted() const;
    // The file name of the effect the person chose for the game that is running now (HomeWidgets::gameEffectFor), nullopt when no game runs or it has none.
    [[nodiscard]] std::optional<QString> gameEffectWanted() const;
    [[nodiscard]] QUrl widgetUrl() const { return QUrl::fromLocalFile(m_widgetFile); }

    void setGamingHandler(std::function<bool()> handler) { m_showGaming = std::move(handler); }
    void setThemeHandler(std::function<bool(const QString &)> handler) { m_showTheme = std::move(handler); }
    void setNightHandlers(std::function<bool(int, int)> start, std::function<void()> end)
    {
        m_startNight = std::move(start);
        m_endNight = std::move(end);
    }
    // The profiles of the module (Profiles.h), for D-Bus and the local endpoint: set one by its name, step through the list, the list and the active one.
    struct ProfileHandlers
    {
        std::function<bool(const QString &)> set;
        std::function<bool(int)> step;
        std::function<QStringList()> list;
        std::function<QString()> active;
    };
    void setProfileHandlers(ProfileHandlers handlers) { m_profiles = std::move(handlers); }
    void setScreensaverTestHandler(std::function<bool(const QString &)> handler) { m_testScreensaver = std::move(handler); }
    void setThemePreviewHandler(std::function<bool(const QString &)> handler) { m_previewTheme = std::move(handler); }

    // The wallpaper of the theme being shown (a catalog name), or empty for a theme that has none. While
    // a theme has one, the screen shows it without touching the saved choice; a theme without one gives
    // the saved choice back. Choosing a wallpaper with the dial still saves that choice as before.
    void setThemeWallpaper(const QString &name);

    // Takes the last wallpaper chosen, if it is still in the catalog.
    void restore();

public Q_SLOTS:
    bool ShowGaming();
    // Shows the theme whose page is named so on the module (and, if the pages file has just
    // been changed, as soon as it is read). False when there is none.
    bool ShowTheme(const QString &page);
    // Goes to the profile of this name (a valid one that has a file: see PagesController::setProfile); `StepProfile` goes that many places on in
    // the list, round (negative: back). False when it cannot be done. `Profiles` is the list, "default" first; `ActiveProfile` the one shown.
    bool SetProfile(const QString &name);
    bool StepProfile(int steps);
    [[nodiscard]] QStringList Profiles() const;
    [[nodiscard]] QString ActiveProfile() const;
    // Bosun has this theme's tab open: shows it on the module, which stays on it (the last theme looked at). False while a game runs.
    bool PreviewTheme(const QString &page);
    // Bosun's "Test" button of a screensaver video (as the list writes it): shows it on the module for a short time, until a key
    // or a dial is used. False when it cannot be shown (a game, no module, one already running, not a video of the list).
    bool TestScreensaver(const QString &video);
    // Bosun's "Lights off until morning": the module and the rings go dark until the next HH:MM (NightController.h). False for an hour or a minute out of range.
    // `EndNight` brings the lights back now. Asked again during a night, StartNight only moves the end.
    bool StartNight(int hour, int minute);
    void EndNight();
    // Shows this wallpaper (a catalog name such as "manga-classic/manga-classic-01.jpg").
    // False if the name is unknown or the frame could not be drawn.
    bool SetWallpaper(const QString &name);
    // Stops drawing; the screen keeps what it shows.
    void ClearWallpaper();
    [[nodiscard]] QStringList Wallpapers() const;

Q_SIGNALS:
    // The screen with the name and place of the wallpaper being chosen was sent to the module.
    void choosingLabelShown();
    void gameActiveChanged(bool active);
    // The keys wanted for the running game changed (a game started or ended, or its keys were edited). Carries what to light, never anything about key presses.
    void gameKeysChanged(const std::optional<galleon::keyboard::GameKeys> &keys);
    void gameEffectChanged(const std::optional<QString> &effect);
    void gameArtworkModeChanged(bool active);
    void gameArtworkPendingChanged(bool pending);
    void gameArtworkChoiceCancelled();
    void wallpaperChanged();
    void deckAvailableChanged();

private:
    std::function<bool()> m_showGaming;
    std::function<bool(const QString &)> m_showTheme;
    ProfileHandlers m_profiles;
    std::function<bool(const QString &)> m_previewTheme;
    std::function<bool(const QString &)> m_testScreensaver;
    std::function<bool(int, int)> m_startNight;
    std::function<void()> m_endNight;
    void applyThemeWallpaper();
    // The wallpaper shown when none was ever chosen (the first of the catalog), "" when there is none or the person took it off on purpose.
    [[nodiscard]] QString defaultWallpaperName() const;
    QString m_themeWallpaper;       // what the current theme asks for (may be unknown to the catalog)
    bool m_themeWallpaperShown = false; // the screen shows it now, in place of the saved choice
    [[nodiscard]] QVariantMap themeProperties();
    void tick();
    bool draw();
    bool sendScreen(const QImage &frame);
    int m_failedSends = 0;
    std::uint32_t m_barRgb = 0xffffff;
    bool m_suspended = false;
    bool m_gameArtworkChoosing = false;
    bool m_gameShown = false;
    bool m_lastGameActive = false;
    std::optional<galleon::keyboard::GameKeys> m_lastGameKeys;
    std::optional<QString> m_lastGameEffect;
    bool m_choosingWallpaper = false;
    bool m_themeChoosing = false;
    QString m_themeName;
    std::uint32_t m_themeRgb = 0;
    [[nodiscard]] bool wantsNowPlaying() const;
    bool drawNowPlaying();
    void onNowPlayingChanged();
    // Picks what the cover square shows: the cover, else the player's icon.
    void updateCoverImage();
    [[nodiscard]] QImage iconImage(const QString &iconName);
    // A picture of the local video being played, from the cache; if it is not
    // there yet, FFmpeg is asked for it and thumbnailReady comes later.
    [[nodiscard]] QString thumbnailFor(const NowPlaying &track);
    void scheduleNextMinute();
    void checkDeck();

    HomeWidgets m_homeWidgets;
    galleon::StreamDeck *m_deck;
    ScreenRenderer *m_renderer;
    WallpaperCatalog m_catalog;
    QString m_widgetFile;
    MediaController *m_media;
    ScreenRenderer *m_nowPlayingRenderer;
    VideoThumbnails *m_thumbnails;
    CoverLoader m_cover;
    ScreenConfig m_screenConfig;
    QString m_coverId; // changes with every cover, so the widget never reuses an old one
    QString m_shownImageKey; // what m_coverId stands for: "cover:<url>" or "icon:<name>"
    bool m_coverIsIcon = false;
    QHash<QString, QImage> m_icons; // theme icons already turned into images (a handful)
    int m_coverSerial = 0;
    QString m_lastArtUrl;   // the track the cover address was worked out for
    QString m_lastTrackUrl;
    QString m_wantedCover;  // that address: the player's, or an image next to the file
    bool m_showedNowPlaying = false; // for the log: what the screen last showed
    QString m_wallpaper; // catalog name, empty when nothing is shown
    QTimer m_minuteTimer;
    QTimer m_holdTimer;   // the wallpaper is kept for a moment, then the track returns
    bool m_holding = false;
    void startHold();
    [[nodiscard]] QString choosingLabel();
    int m_countdown = 0; // seconds left of the validation, shown over the wallpaper; 0 = none
    QTimer m_previewTimer; // groups the wallpaper steps of a turning dial into few pictures
    void showStepped();
    [[nodiscard]] int previewRest() const;
    int m_lastPreviewMs = 0;
    void persistWallpaper();
    bool m_previewPending = false;
    QTimer m_deckTimer;
    bool m_wasAvailable = false;
};

} // namespace galleond
