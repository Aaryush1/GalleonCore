// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Wiring.h"

#include "GameKeysLighting.h"
#include "KeysFxApplier.h"
#include "LightingController.h"
#include "PagesController.h"
#include "ScreenController.h"
#include "ScreensaverController.h"
#include "ScreensaverFollower.h"

namespace galleond {

void connectGameToScreensaver(ScreenController &screen, ScreensaverController &screensaver)
{
    QObject::connect(&screen, &ScreenController::gameActiveChanged, &screensaver, &ScreensaverController::setInhibited);
    screensaver.setInhibited(screen.gameActive());
}

void connectGameToKeyboard(ScreenController &screen, LightingController &lighting, GameKeysLighting &gameKeys)
{
    GameKeysLighting *keys = &gameKeys;
    QObject::connect(&screen, &ScreenController::gameKeysChanged, &lighting,
                     [keys](const std::optional<galleon::keyboard::GameKeys> &wanted) { keys->show(wanted); });
    QObject::connect(&lighting, &LightingController::activeChanged, &screen, [keys](bool active) {
        if (active)
            keys->showAgain();
    });
    keys->show(screen.gameKeysWanted());
}

void connectGameToEffect(ScreenController &screen, KeysFxApplier &applier)
{
    KeysFxApplier *fx = &applier;
    QObject::connect(&screen, &ScreenController::gameEffectChanged, fx, [fx](const std::optional<QString> &file) { fx->setGameEffect(file); });
    fx->setGameEffect(screen.gameEffectWanted());
}

void connectScreensaverToKeyboard(ScreensaverController &screensaver, ScreensaverFollower &follower)
{
    QObject::connect(&screensaver, &ScreensaverController::frameShown, &follower, &ScreensaverFollower::onFrame);
    QObject::connect(&screensaver, &ScreensaverController::activeChanged, &follower, &ScreensaverFollower::setScreensaverActive);
}

void connectPagesToScreen(PagesController &pages, ScreenController &screen)
{
    PagesController *p = &pages;
    ScreenController *s = &screen;

    const auto showState = [p, s] {
        const Theme *theme = p->currentTheme();
        s->setTheme(theme ? theme->name : QString(), theme ? theme->rgb : 0, p->themeMode());
        s->setThemeWallpaper(theme ? theme->wallpaper : QString());
        std::uint32_t bar = 0xffffff;
        if (p->wallpaperMode())
            bar = 0xff00ff;
        else if (p->themeMode() && theme)
            bar = theme->rgb;
        s->setBottomBar(bar, p->wallpaperMode());
    };
    for (auto signal : {&PagesController::themeChanged, &PagesController::themeModeChanged,
                        &PagesController::wallpaperModeChanged})
        QObject::connect(p, signal, s, showState);
    QObject::connect(p, &PagesController::wallpaperStep, s, [s](int steps) { s->stepWallpaper(steps); });
    QObject::connect(p, &PagesController::screenConfigChanged, s, [p, s] { s->setScreenConfig(p->screenConfig()); });
    QObject::connect(p, &PagesController::wallpaperCountdown, s, [s](int left) { s->setCountdown(left); });
    QObject::connect(s, &ScreenController::choosingLabelShown, p, [p] { p->wallpaperLabelShown(); });
    QObject::connect(s, &ScreenController::gameArtworkModeChanged, p, &PagesController::setGameArtworkMode);
    QObject::connect(s, &ScreenController::gameArtworkPendingChanged, p, &PagesController::setGameArtworkPending);
    QObject::connect(s, &ScreenController::gameArtworkChoiceCancelled, p, &PagesController::cancelGameArtworkChoice);
    showState();
    s->setScreenConfig(p->screenConfig());
}

} // namespace galleond
