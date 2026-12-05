// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <galleon/keyboard/KeysFx.h>

#include <optional>

namespace bosun {

// The keyboard effects the person has (`*.keys-fx`, docs/KEYS_FX.md), as the settings window shows them: the files of one folder (KeysFxLibrary.h), the one that is
// played (active.keys-fx, which galleond reads while the live lighting is on), the ones that come with the program to start from. Bosun only works on those files; it
// never opens the keyboard and never learns a key press. An empty folder path (a preview run) keeps nothing and writes nothing.
//
// Every file is untrusted data: it is listed by the name found in it, used only when the strict reader accepts it, and a file name that comes from the window must be
// one the library would have made (no path is ever built from it).
class KeysFxStore : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList effects READ effects NOTIFY changed) // [{file, name, usable, active, why}, ...], by name
    Q_PROPERTY(QString activeName READ activeName NOTIFY changed) // the name of the effect that is played, "" when there is none
    Q_PROPERTY(QStringList presetNames READ presetNames CONSTANT) // what addPreset(index) makes
    Q_PROPERTY(QString lastFile READ lastFile NOTIFY changed)     // the file that create, importFrom or addPreset made last ("" before any)
    // An effect that was offered as a file (offerFile) and waits for the person's answer: {} when nothing waits, else {name, savedAs, taken, duration, keyframes, pictures,
    // loop} for an effect the strict reader accepted, or {error} for a file that was refused (shown so that the person knows why nothing was added).
    Q_PROPERTY(QVariantMap incoming READ incoming NOTIFY incomingChanged)

public:
    explicit KeysFxStore(QString folder = {}, QObject *parent = nullptr);

    [[nodiscard]] QVariantList effects() const { return m_effects; }
    [[nodiscard]] QString activeName() const { return m_activeName; }
    [[nodiscard]] QString lastFile() const { return m_lastFile; }
    [[nodiscard]] QStringList presetNames() const;

    // Each returns "" when done, else why not. They read the folder again afterwards, so the list is what is on disk.
    Q_INVOKABLE [[nodiscard]] QString use(const QString &file);
    Q_INVOKABLE [[nodiscard]] QString stop();
    Q_INVOKABLE [[nodiscard]] QString remove(const QString &file);
    // Saves one of the effects that come with the program (it is not played until the person chooses it).
    Q_INVOKABLE [[nodiscard]] QString addPreset(int index);
    // A new effect to start from, in the folder; lastFile says which file it is.
    Q_INVOKABLE [[nodiscard]] QString create();
    // An effect that was given as a file anywhere on the disk (untrusted: read by the strict reader and written again, see importKeysFx); lastFile says its file.
    Q_INVOKABLE [[nodiscard]] QString importFrom(const QString &path);
    // A file was given to Bosun (a double click on a .keys-fx file): it is read in full by the strict reader and shown, never added yet. One offer waits at a time (a later
    // one replaces it). Nothing is saved before confirmIncoming.
    Q_INVOKABLE void offerFile(const QString &path);
    // The person said yes: the effect that was SHOWN (not the file read again) is saved, under a free name if the name was taken (never over an effect that is there).
    // "" when done (lastFile says the file; the offer is over), else why not (the offer stays).
    Q_INVOKABLE [[nodiscard]] QString confirmIncoming();
    // The person said no (or the offer was only an error to read).
    Q_INVOKABLE void dismissIncoming();
    // Writes the effect of a file of the list to `path` (named something.keys-fx).
    Q_INVOKABLE [[nodiscard]] QString exportTo(const QString &file, const QString &path);
    // Reads the folder again (the window opens, or a file was dropped in the folder).
    Q_INVOKABLE void refresh();

    [[nodiscard]] QVariantMap incoming() const { return m_incomingInfo; }

Q_SIGNALS:
    void changed();
    void incomingChanged();

private:
    QString m_folder;
    QVariantList m_effects;
    QString m_activeName;
    QString m_lastFile;
    std::optional<galleon::keyboard::KeysFx> m_incoming; // the effect shown, as the reader understood it (renamed when its name was taken)
    QVariantMap m_incomingInfo;
};

} // namespace bosun
