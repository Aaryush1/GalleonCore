// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <galleon/keyboard/KeysFx.h>

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <optional>
#include <vector>

namespace bosun {

// The editor of ONE keyboard effect (`*.keys-fx`, docs/KEYS_FX.md): the effect of a file of the list is opened as a DRAFT, changed one value at a time, and written back over
// the same file or as a copy. Every change goes through the pure functions of KeysFxEdit.h, so the draft always passes the checks of the format and a change that would
// break a rule is refused when it is made (with the reason), not when the file is saved. Bosun only works on the files of the folder: it never opens the keyboard, and a
// reaction is a colour and the settings of a glow or a ripple, never anything about key presses. An empty folder (a preview run) opens nothing.
//
// If the effect that is saved is the one that is played (active.keys-fx is the same effect), the played copy is renewed, so that galleond shows the change without a second step.
class KeysFxEditor : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool editing READ editing NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(double duration READ duration NOTIFY changed)                // seconds
    Q_PROPERTY(bool loop READ loop NOTIFY changed)
    Q_PROPERTY(QVariantList keyframes READ keyframes NOTIFY changed)        // [{at, colour, fade}, ...] in the order of time
    Q_PROPERTY(bool glowOn READ glowOn NOTIFY changed)
    Q_PROPERTY(QString glowColour READ glowColour NOTIFY changed)
    Q_PROPERTY(bool rippleOn READ rippleOn NOTIFY changed)
    Q_PROPERTY(QString rippleColour READ rippleColour NOTIFY changed)
    Q_PROPERTY(int rippleSpeed READ rippleSpeed NOTIFY changed)              // mm per second
    Q_PROPERTY(int rippleWidth READ rippleWidth NOTIFY changed)              // mm
    Q_PROPERTY(double rippleDuration READ rippleDuration NOTIFY changed)     // seconds
    Q_PROPERTY(QVariantList textures READ textures NOTIFY changed)           // [{id, used}, ...]: the SVG pictures of the effect
    Q_PROPERTY(bool usesTextures READ usesTextures NOTIFY changed)           // a colour shows a picture: the preview is drawn key by key
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)                         // something was changed and not saved
    Q_PROPERTY(QString problem READ problem NOTIFY changed)                  // "" when the draft passes the checks

public:
    explicit KeysFxEditor(QString folder = {}, QObject *parent = nullptr);

    [[nodiscard]] bool editing() const { return m_editing; }
    [[nodiscard]] QString name() const;
    [[nodiscard]] double duration() const { return m_effect.duration; }
    [[nodiscard]] bool loop() const { return m_effect.loop; }
    [[nodiscard]] QVariantList keyframes() const;
    [[nodiscard]] bool glowOn() const;
    [[nodiscard]] QString glowColour() const;
    [[nodiscard]] bool rippleOn() const;
    [[nodiscard]] QString rippleColour() const;
    [[nodiscard]] int rippleSpeed() const;
    [[nodiscard]] int rippleWidth() const;
    [[nodiscard]] double rippleDuration() const;
    [[nodiscard]] QVariantList textures() const;
    [[nodiscard]] bool usesTextures() const;
    [[nodiscard]] bool dirty() const { return m_dirty; }
    [[nodiscard]] QString problem() const;

    // Each returns "" when done, else why not; a refused change leaves the draft as it was.
    Q_INVOKABLE [[nodiscard]] QString open(const QString &file); // the effect of a file of the list, as the draft
    Q_INVOKABLE void close();                                    // the draft is dropped (nothing is written)
    Q_INVOKABLE [[nodiscard]] QString setName(const QString &name);
    Q_INVOKABLE [[nodiscard]] QString setDuration(double seconds);
    Q_INVOKABLE [[nodiscard]] QString setLoop(bool loop);
    Q_INVOKABLE [[nodiscard]] QString addKeyframe();
    Q_INVOKABLE [[nodiscard]] QString removeKeyframe(int index);
    Q_INVOKABLE [[nodiscard]] QString setKeyframeTime(int index, double seconds);
    Q_INVOKABLE [[nodiscard]] QString setKeyframeColour(int index, const QString &colour);
    Q_INVOKABLE [[nodiscard]] QString setKeyframeFade(int index, bool fade);
    // A picture file (SVG) given by the person, added to the effect as a texture. The file is untrusted: size-limited and checked as a whole, refused with the reason.
    Q_INVOKABLE [[nodiscard]] QString addTexture(const QString &path);
    Q_INVOKABLE [[nodiscard]] QString removeTexture(int index);
    // The picture shown over a colour: the id of one of the textures of the effect, or "" for none.
    Q_INVOKABLE [[nodiscard]] QString setKeyframeTexture(int index, const QString &id);
    Q_INVOKABLE [[nodiscard]] QString setGlow(bool on, const QString &colour);
    Q_INVOKABLE [[nodiscard]] QString setRipple(bool on, const QString &colour, int speed, int width, double duration);
    // Writes the draft over the file it was opened from, or as a new file of the list under its name. After a good save the draft is clean and still open.
    // The base colour of the draft `seconds` after it started (what galleond would show), as "#rrggbb": for the preview. Reads the draft only.
    Q_INVOKABLE [[nodiscard]] QString colourAt(double seconds) const;
    // The same for every LED of the keyboard, for an effect with pictures: {"<led>": "#rrggbb"}, from the same functions galleond plays (the looks of the keyframes and
    // their mix). Empty when no colour shows a picture. Reads the draft only.
    Q_INVOKABLE [[nodiscard]] QVariantMap ledColoursAt(double seconds) const;
    Q_INVOKABLE [[nodiscard]] QString save();
    Q_INVOKABLE [[nodiscard]] QString saveAsCopy();

Q_SIGNALS:
    void changed();
    // The files of the list were changed (a save): whoever shows the list reads it again.
    void saved();

private:
    // Applies a change to the draft: refused (with the reason) or kept, and said.
    template <typename Change>
    QString edit(Change change);

    // The pictures of the keyframes, worked out when first asked after a change of the draft (drawing the textures takes a moment): `m_looksFor` says it is current.
    const std::vector<galleon::keyboard::KeysFxLedColours> &looks() const;
    mutable std::optional<std::vector<galleon::keyboard::KeysFxLedColours>> m_looks;
    mutable bool m_looksFor = false;

    QString m_folder;
    QString m_file;
    galleon::keyboard::KeysFx m_effect;
    bool m_editing = false;
    bool m_dirty = false;
};

} // namespace bosun
