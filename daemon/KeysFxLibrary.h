// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <galleon/keyboard/KeysFx.h>

#include <QList>
#include <QString>

#include <string>

#include <optional>
#include <vector>

namespace galleond {

// The effects the person has, as files of one folder (keys-fx/ in the configuration folder, KeysFxApplier.h): every `<name>.keys-fx` is an effect they can use, and
// `active.keys-fx` is the copy that galleond plays. Bosun and galleond meet only through this folder: Bosun never opens the keyboard.
//
// All of it is file work on data that is UNTRUSTED (a file the person was given may be dropped in the folder): a file is listed by the name that readKeysFx finds in it
// and used only if readKeysFx accepts it, a file that is refused is listed as unusable and never played, the number of files and the size read are bounded, and a file
// NAME that comes from a caller (the window) must be one this code would have made itself (isSafeKeysFxFileName), so that no path can be built from it. Nothing here
// reads, keeps or writes anything about key presses.

inline constexpr int MaxKeysFxLibraryFiles = 64; // files looked at in the folder: more are not listed
inline constexpr const char *ActiveKeysFxFileName = "active.keys-fx";

struct KeysFxEntry
{
    QString file;       // the file name in the folder, always a safe one
    QString name;       // the name written in the file ("" when the file is not usable)
    bool usable = false; // readKeysFx accepts the file
    bool active = false; // it is the effect that galleond plays (the same bytes as active.keys-fx)
    QString why;        // when not usable: the reason, for a person to read
};

// `<letters, digits and hyphens>.keys-fx`, 1 to 48 characters before the extension, starting with a letter or a digit, and never the name of the active copy.
[[nodiscard]] bool isSafeKeysFxFileName(const QString &file);
// The file name an effect is saved under: its name in lower case with every other character made a hyphen ("Ocean 2" -> "ocean-2.keys-fx"); "effect.keys-fx" when
// nothing is left. Always a safe name.
[[nodiscard]] QString keysFxFileNameFor(const std::string &name);

// The effects of the folder, by name; a folder that does not exist is an empty list.
[[nodiscard]] QList<KeysFxEntry> listKeysFxLibrary(const QString &folder);
// Makes `file` the effect that is played: checked in full, then copied to active.keys-fx atomically. "" when done, else why not (nothing changes then).
[[nodiscard]] QString useKeysFx(const QString &folder, const QString &file);
// No effect is played: active.keys-fx is removed. "" when done (also when there was none), else why not.
[[nodiscard]] QString stopKeysFx(const QString &folder);
// Saves the effect under keysFxFileNameFor(name), or under that name with a number when it is taken (never over another effect), and gives the file name. "" when
// done, else why not (an effect that does not pass check() is refused; the folder is full).
[[nodiscard]] QString saveKeysFx(const QString &folder, const galleon::keyboard::KeysFx &effect, QString *file = nullptr);
// Removes the file of an effect (never active.keys-fx: stopKeysFx does that). "" when done, else why not.
[[nodiscard]] QString removeKeysFx(const QString &folder, const QString &file);

// The effect of a file of the folder, read in full by the strict reader. "" when done, else why not (a name that is not a safe one, a file that cannot be read, a refusal of the reader).
[[nodiscard]] QString loadKeysFx(const QString &folder, const QString &file, galleon::keyboard::KeysFx *effect);
// Writes an edited effect over the file of an effect that is already in the folder (never creates one, never active.keys-fx): checked in full, then written atomically.
// "" when done, else why not (nothing is written then).
[[nodiscard]] QString replaceKeysFx(const QString &folder, const QString &file, const galleon::keyboard::KeysFx &effect);

// An effect that was given to the person, as a file anywhere on the disk: the file is UNTRUSTED. It must be a regular file of at most the size of an effect, is read
// by the strict reader, and what is saved in the folder is the effect the reader understood, written again by this code under a safe name (never the bytes of the
// file as they came, and never a name taken from the file). "" when done (`file` is then the file name in the folder), else why not (nothing is written then).
[[nodiscard]] QString importKeysFx(const QString &folder, const QString &source, QString *file = nullptr);

// The effect of a file given to the person, read in full by the strict reader and nothing else: the same checks as importKeysFx (a regular file of at most the size of an
// effect, nothing it does not accept), but nothing is saved. It is what Bosun reads to show an effect before asking whether to import it. "" when done, else why not.
[[nodiscard]] QString readKeysFxFile(const QString &source, galleon::keyboard::KeysFx *effect);
// Whether a usable effect of the folder has this name (without regard to case). The name of an effect is what the person sees, so it is what is looked at; the file an
// effect is saved in is chosen by saveKeysFx, which never writes over a file whatever the names are.
[[nodiscard]] bool keysFxNameIsTaken(const QString &folder, const std::string &name);

// `name` when no effect of the folder has it, else the first of "name (2)", "name (3)", ... that is free (cut to fit the longest name an effect may have): what an
// effect that was given to the person is called when it is added next to one of the same name.
[[nodiscard]] std::string keysFxFreeName(const QString &folder, const std::string &name);

// The text of a picture file given to the person (an SVG texture for an effect): UNTRUSTED. It must be a regular file of at most MaxSvgTextureBytes (a folder, a device
// or a pipe is refused; a pipe could block the window), and only that many bytes are ever read. What the text holds is not looked at here: addKeysFxTexture runs
// checkSvgTexture on it. "" when done (`svg` receives the text), else why not.
[[nodiscard]] QString readSvgTextureFile(const QString &path, std::string *svg);
// Writes the effect of a file of the folder to `destination` (a name ending in .keys-fx, chosen by the person), after reading it in full and writing it again, atomically.
// Never over the played copy. "" when done, else why not.
[[nodiscard]] QString exportKeysFx(const QString &folder, const QString &file, const QString &destination);
// A new effect to start from, saved in the folder under a free name (see saveKeysFx).
[[nodiscard]] QString createKeysFx(const QString &folder, QString *file = nullptr);

// The effects that come with the program, to start from: a few names, each a valid effect (a test checks it).
[[nodiscard]] std::vector<galleon::keyboard::KeysFx> keysFxPresets();

} // namespace galleond
