// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <galleon/keyboard/GameKeys.h>

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <optional>

// The keys that the game mode lights for a game, as they are stored in the game profile of widgets.json (next to its title and image):
//
//   "profiles": { "game.exe": { "title": "...", "image": "...", "keys": ["W", "A", "S", "D"], "colour": "#ff7800", "effect": "ocean.keys-fx" } }
//
// `effect` is the file name of an effect of the library (KeysFxLibrary.h) that is played while the game runs, instead of the active one (docs/KEYS_FX.md,
// "An effect per game"). It is a NAME only, never a path: it must be a name as isSafeKeysFxFileName accepts, so that no path can be built from it.
// It is independent of `keys`: a game may have one, the other or both. Whether the file exists is looked at when the game starts, not here.
//
// Reading and writing only, pure: the model and its checks are lib/keyboard/GameKeys.h. widgets.json is a file that a person can edit and that can be
// damaged, so what is read here is untrusted data: a profile whose `keys` or `colour` is not valid keeps its title and image, and loses its keys, never
// "repaired" or half-read (an invalid entry is ignored, AGENTS.md). Nothing here reads a key press.
namespace galleond {

inline constexpr int MaxGameProfiles = 100;
// A name of a key is a few words ("Left Shift"): longer than this is not a key name, and is refused before it is looked up.
inline constexpr int MaxGameKeyNameChars = 32;
// The titles of the games installed on this computer that the menu of the "Mode Jeu" tab takes: a title is at most this long, and there are at most so many.
inline constexpr int MaxGameTitleChars = 120;
inline constexpr int MaxInstalledGameTitles = 500;

// The key of a game profile for a process or a path: the file name, lower case, with "/" or "\\" cut away ("C:\\Games\\Game.EXE" gives "game.exe"). Pure.
[[nodiscard]] QString gameProfileKey(const QString &process);

// "#rrggbb", exactly: a "#" and six hexadecimal digits (the capitals do not matter). Nothing else is accepted: no short form, no name, no spaces.
[[nodiscard]] std::optional<galleon::keyboard::Rgb> parseGameColour(const QString &text);
[[nodiscard]] QString gameColourText(galleon::keyboard::Rgb colour); // "#rrggbb", lower case

// The keys of a game from its profile: `keys` is a list of 1 to MaxGameKeys strings, each a name of the table of KeyIdentity.h and each key once, and
// `colour`, when there is one, is "#rrggbb" (the default colour otherwise). The names come back in their own form ("w" gives "W"). nullopt for no
// `keys`, or for anything that is not valid: a key list is never half-read. Pure.
[[nodiscard]] std::optional<galleon::keyboard::GameKeys> parseGameKeys(const QVariantMap &profile);

// The effect of a game from its profile: `effect` is a string that isSafeKeysFxFileName accepts. nullopt for none, or for anything else (a path, a name with a
// "/", "..", the name of the active copy, a number...). Never half-read. Pure.
[[nodiscard]] std::optional<QString> parseGameEffect(const QVariantMap &profile);

// {"keys": [...], "colour": "#rrggbb"} for the profile: the names in their own form and the colour in lower case. The keys must pass check().
[[nodiscard]] QVariantMap encodeGameKeys(const galleon::keyboard::GameKeys &keys);

// The profiles of a file as they may be used: an entry that is not a map is dropped, and a profile whose `keys` or `colour` is not valid loses both
// (a `colour` with no usable `keys` is nothing), and one whose `effect` is not valid loses only that. Titles and images are left as they are. Pure.
[[nodiscard]] QVariantMap sanitizeGameProfiles(QVariantMap profiles);

// A profile that holds nothing worth keeping (no keys, no effect, no title, no image) is removed from the file instead of being written empty. Pure.
[[nodiscard]] bool isEmptyGameProfile(const QVariantMap &profile);

// What a click on a key of the drawing does to the list of keys of a game: the key is taken away when it is in the list, else added at the end. The names
// are those of KeyIdentity.h and the list keeps them in their own form. `problem` says why nothing changed (not a key, or the list already holds
// MaxGameKeys), else it is empty. Pure.
struct GameKeyToggle
{
    QStringList keys;
    QString problem;
};
[[nodiscard]] GameKeyToggle toggledGameKey(const QStringList &keys, const QString &name);

// The "FPS" preset (the physical W, A, S and D) as names; and the name of the key of a HID usage ("" when it has none), for the click on the drawing.
[[nodiscard]] QStringList fpsGameKeyNames();
[[nodiscard]] QString gameKeyNameOfUsage(int usage);

// One entry of the menu of games in the "Mode Jeu" tab: ONE GAME, which can have several executables (the launcher, the shipping build...), each with
// its own profile and the same title. `id` is what the choice is remembered by.
struct GameMenuEntry
{
    QString id;           // the title in lower case, or the executable when there is no title
    QString label;        // what the menu shows
    QStringList processes; // the profile keys of the game, sorted
    bool running = false; // the game that runs now
};

// The games of the menu, sorted by name without regard to the capitals: the profiles are grouped by title (case-insensitive), so a game with four
// executables is one entry; a profile without a title stands alone under its executable. The game that runs now (`runningProcess`, with its title when
// it has one) is added to the entry of its title or, failing that, is an entry of its own, so that a game seen for the first time can be chosen. Pure.
// `installedTitles` are the games found installed on this computer (Steam, Epic, GOG, Heroic, Lutris...): each is an entry, with no executable until one is
// seen, so that a game can be given keys before its first launch.
[[nodiscard]] QList<GameMenuEntry> gameMenuEntries(const QVariantMap &profiles, const QString &runningProcess, const QString &runningTitle,
                                                   const QStringList &installedTitles = {});

// The profile key under which the keys of a game that has no executable yet are kept: "game:" and its title in lower case, a "/" or "\\" of the title
// replaced by "-" (gameProfileKey would cut at it). The profile also holds the title, which is what finds it again. Pure.
[[nodiscard]] QString gameTitleProfileKey(const QString &title);

// The profile that holds the keys for a running game: the profile of its executable when that has keys, else the first profile (in key order) with the
// same title, whatever the capitals, that has valid keys. nullopt when there is none. Pure.
[[nodiscard]] std::optional<galleon::keyboard::GameKeys> gameKeysForRunning(const QVariantMap &profiles, const QString &process, const QString &title);

// The effect of a game that runs, found as its keys are: the profile of its executable when that has an effect, else the first profile (in key order) with the
// same title that has one. nullopt when there is none. Pure.
[[nodiscard]] std::optional<QString> gameEffectForRunning(const QVariantMap &profiles, const QString &process, const QString &title);

} // namespace galleond
