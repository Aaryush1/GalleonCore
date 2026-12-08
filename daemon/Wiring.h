// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace galleond {

class GameKeysLighting;
class KeysFxApplier;
class LightingController;
class PagesController;
class ScreenController;
class ScreensaverController;
class ScreensaverFollower;

// Makes the screen follow the pages: the theme's name and colour along the top,
// the line along the bottom (magenta while the wallpaper is being chosen, the
// theme's colour while the theme is, white for the player control), the
// wallpaper steps of the dial, and the screen settings. Used by galleond and by
// the tests, so they run the same code. Both objects must outlive the connections.
void connectPagesToScreen(PagesController &pages, ScreenController &screen);
void connectGameToScreensaver(ScreenController &screen, ScreensaverController &screensaver);
// Game mode on the keyboard: the keys chosen for the running game are lit while it runs, under the reserved signal client, and lit again when the live
// lighting comes back. The one place where the screen side (which game runs) meets the keyboard side (the lighting); neither knows the other.
// All three objects must outlive the connections.
void connectGameToKeyboard(ScreenController &screen, LightingController &lighting, GameKeysLighting &gameKeys);
// The effect the person chose for the running game is played by the applier instead of the active one, and the active one comes back when the game ends.
void connectGameToEffect(ScreenController &screen, KeysFxApplier &applier);
// The keyboard follows the screensaver (ScreensaverFollower.h): the pictures shown on the module, and its start and end, go to the keyboard side. The second place, after
// the game, where the module side meets the keyboard side; neither knows the other. Both objects must outlive the connections.
void connectScreensaverToKeyboard(ScreensaverController &screensaver, ScreensaverFollower &follower);

} // namespace galleond
