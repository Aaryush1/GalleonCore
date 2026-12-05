// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "KeysFxEditor.h"

#include <GameKeysConfig.h>
#include <KeysFxEdit.h>
#include <KeysFxLibrary.h>
#include <LedPositions.h>

#include <QFileInfo>
#include <QVariantMap>

#include <algorithm>

namespace bosun {

namespace {

using galleon::keyboard::KeysFxInstruction;
using galleon::keyboard::KeysFxReaction;

const KeysFxInstruction *firstOf(const galleon::keyboard::KeysFx &effect, KeysFxReaction reaction)
{
    const auto found = std::ranges::find_if(effect.instructions, [reaction](const KeysFxInstruction &i) { return i.reaction == reaction; });
    return found == effect.instructions.end() ? nullptr : &*found;
}

} // namespace

KeysFxEditor::KeysFxEditor(QString folder, QObject *parent) : QObject(parent), m_folder(std::move(folder)) {}

QString KeysFxEditor::name() const
{
    return QString::fromStdString(m_effect.name);
}

QVariantList KeysFxEditor::keyframes() const
{
    QVariantList list;
    for (const auto &keyframe : m_effect.keyframes) {
        list.push_back(QVariantMap{{QStringLiteral("at"), keyframe.at},
                                   {QStringLiteral("colour"), galleond::gameColourText(keyframe.colour)},
                                   {QStringLiteral("fade"), keyframe.blend == galleon::keyboard::KeysFxBlend::Fade},
                                   {QStringLiteral("texture"), QString::fromStdString(keyframe.texture)}});
    }
    return list;
}

bool KeysFxEditor::glowOn() const
{
    return firstOf(m_effect, KeysFxReaction::Glow) != nullptr;
}

QString KeysFxEditor::glowColour() const
{
    const auto *glow = firstOf(m_effect, KeysFxReaction::Glow);
    return glow != nullptr ? galleond::gameColourText(glow->colour) : QStringLiteral("#00c8ff");
}

bool KeysFxEditor::rippleOn() const
{
    return firstOf(m_effect, KeysFxReaction::Ripple) != nullptr;
}

QString KeysFxEditor::rippleColour() const
{
    const auto *ripple = firstOf(m_effect, KeysFxReaction::Ripple);
    return ripple != nullptr ? galleond::gameColourText(ripple->colour) : QStringLiteral("#80c0ff");
}

int KeysFxEditor::rippleSpeed() const
{
    const auto *ripple = firstOf(m_effect, KeysFxReaction::Ripple);
    return ripple != nullptr ? static_cast<int>(ripple->ripple.speed) : static_cast<int>(galleon::keyboard::RippleSettings{}.speed);
}

int KeysFxEditor::rippleWidth() const
{
    const auto *ripple = firstOf(m_effect, KeysFxReaction::Ripple);
    return ripple != nullptr ? static_cast<int>(ripple->ripple.width) : static_cast<int>(galleon::keyboard::RippleSettings{}.width);
}

double KeysFxEditor::rippleDuration() const
{
    const auto *ripple = firstOf(m_effect, KeysFxReaction::Ripple);
    return ripple != nullptr ? ripple->ripple.duration : galleon::keyboard::RippleSettings{}.duration;
}

QString KeysFxEditor::problem() const
{
    return m_editing ? galleond::keysFxProblem(m_effect) : QString();
}

QString KeysFxEditor::open(const QString &file)
{
    if (m_folder.isEmpty())
        return QStringLiteral("there is no folder for the effects here");
    galleon::keyboard::KeysFx loaded;
    QString why = galleond::loadKeysFx(m_folder, file, &loaded);
    if (!why.isEmpty())
        return why;
    m_effect = loaded;
    m_looksFor = false;
    m_file = file;
    m_editing = true;
    m_dirty = false;
    Q_EMIT changed();
    return {};
}

void KeysFxEditor::close()
{
    if (!m_editing)
        return;
    m_editing = false;
    m_dirty = false;
    m_file.clear();
    m_effect = {};
    m_looksFor = false;
    Q_EMIT changed();
}

template <typename Change>
QString KeysFxEditor::edit(Change change)
{
    if (!m_editing)
        return QStringLiteral("no effect is open");
    galleon::keyboard::KeysFx draft = m_effect;
    QString why = change(draft); // a refused change leaves the draft untouched: it is applied to a copy
    if (!why.isEmpty())
        return why;
    if (!(draft == m_effect)) {
        m_effect = draft;
        m_looksFor = false;
        m_dirty = true;
        Q_EMIT changed();
    }
    return {};
}

QString KeysFxEditor::setName(const QString &name)
{
    return edit([&name](auto &effect) { return galleond::setKeysFxName(effect, name.toStdString()); });
}

QString KeysFxEditor::setDuration(double seconds)
{
    return edit([seconds](auto &effect) { return galleond::setKeysFxDuration(effect, seconds); });
}

QString KeysFxEditor::setLoop(bool loop)
{
    return edit([loop](auto &effect) { return galleond::setKeysFxLoop(effect, loop); });
}

QString KeysFxEditor::addKeyframe()
{
    return edit([](auto &effect) { return galleond::addKeysFxKeyframe(effect); });
}

QString KeysFxEditor::removeKeyframe(int index)
{
    if (index < 0)
        return QStringLiteral("there is no such keyframe");
    return edit([index](auto &effect) { return galleond::removeKeysFxKeyframe(effect, static_cast<std::size_t>(index)); });
}

QString KeysFxEditor::setKeyframeTime(int index, double seconds)
{
    if (index < 0)
        return QStringLiteral("there is no such keyframe");
    return edit([index, seconds](auto &effect) { return galleond::setKeysFxKeyframeTime(effect, static_cast<std::size_t>(index), seconds); });
}

QString KeysFxEditor::setKeyframeColour(int index, const QString &colour)
{
    if (index < 0)
        return QStringLiteral("there is no such keyframe");
    return edit([index, &colour](auto &effect) { return galleond::setKeysFxKeyframeColour(effect, static_cast<std::size_t>(index), colour); });
}

QString KeysFxEditor::setKeyframeFade(int index, bool fade)
{
    if (index < 0)
        return QStringLiteral("there is no such keyframe");
    return edit([index, fade](auto &effect) { return galleond::setKeysFxKeyframeFade(effect, static_cast<std::size_t>(index), fade); });
}

QString KeysFxEditor::setGlow(bool on, const QString &colour)
{
    return edit([on, &colour](auto &effect) { return galleond::setKeysFxGlow(effect, on, colour); });
}

QString KeysFxEditor::setRipple(bool on, const QString &colour, int speed, int width, double duration)
{
    return edit([=, &colour](auto &effect) { return galleond::setKeysFxRipple(effect, on, colour, speed, width, duration); });
}

QString KeysFxEditor::colourAt(double seconds) const
{
    return galleond::gameColourText(galleon::keyboard::keysFxColourAt(m_effect, seconds));
}

QVariantList KeysFxEditor::textures() const
{
    QVariantList list;
    for (const auto &texture : m_effect.textures) {
        const bool used = std::ranges::any_of(m_effect.keyframes, [&](const auto &frame) { return frame.texture == texture.id; });
        list.push_back(QVariantMap{{QStringLiteral("id"), QString::fromStdString(texture.id)}, {QStringLiteral("used"), used}});
    }
    return list;
}

bool KeysFxEditor::usesTextures() const
{
    return std::ranges::any_of(m_effect.keyframes, [](const auto &frame) { return !frame.texture.empty(); });
}

QString KeysFxEditor::addTexture(const QString &path)
{
    std::string svg;
    if (const QString why = galleond::readSvgTextureFile(path, &svg); !why.isEmpty())
        return why;
    const std::string name = QFileInfo(path).completeBaseName().toStdString();
    return edit([&](auto &effect) { return galleond::addKeysFxTexture(effect, name, svg); });
}

QString KeysFxEditor::removeTexture(int index)
{
    if (index < 0)
        return QStringLiteral("there is no such texture");
    return edit([index](auto &effect) { return galleond::removeKeysFxTexture(effect, static_cast<std::size_t>(index)); });
}

QString KeysFxEditor::setKeyframeTexture(int index, const QString &id)
{
    if (index < 0)
        return QStringLiteral("there is no such keyframe");
    return edit([&](auto &effect) { return galleond::setKeysFxKeyframeTexture(effect, static_cast<std::size_t>(index), id.toStdString()); });
}

const std::vector<galleon::keyboard::KeysFxLedColours> &KeysFxEditor::looks() const
{
    if (!m_looksFor) {
        m_looks = galleon::keyboard::keysFxLooks(m_effect, galleond::builtInLedPositions());
        m_looksFor = true;
    }
    static const std::vector<galleon::keyboard::KeysFxLedColours> none;
    return m_looks ? *m_looks : none;
}

QVariantMap KeysFxEditor::ledColoursAt(double seconds) const
{
    QVariantMap colours;
    const auto &pictures = looks();
    if (pictures.empty())
        return colours;
    const auto at = galleon::keyboard::keysFxLedColoursAt(m_effect, pictures, seconds);
    for (const auto &position : galleond::builtInLedPositions()) {
        if (position.led >= at.size())
            continue;
        const auto &c = at.at(position.led);
        colours.insert(QString::number(position.led), galleond::gameColourText(c));
    }
    return colours;
}

QString KeysFxEditor::save()
{
    if (!m_editing)
        return QStringLiteral("no effect is open");
    // Is the effect that is saved the one that is played? Looked at BEFORE the file changes: the played copy is the same bytes as the file.
    bool played = false;
    for (const auto &entry : galleond::listKeysFxLibrary(m_folder)) {
        if (entry.file == m_file)
            played = entry.active;
    }
    QString why = galleond::replaceKeysFx(m_folder, m_file, m_effect);
    if (why.isEmpty() && played)
        why = galleond::useKeysFx(m_folder, m_file); // renewed, so that galleond plays the change
    if (!why.isEmpty())
        return why;
    m_dirty = false;
    Q_EMIT changed();
    Q_EMIT saved();
    return {};
}

QString KeysFxEditor::saveAsCopy()
{
    if (!m_editing)
        return QStringLiteral("no effect is open");
    QString file;
    QString why = galleond::saveKeysFx(m_folder, m_effect, &file);
    if (!why.isEmpty())
        return why;
    m_file = file; // the draft is now the copy
    m_dirty = false;
    Q_EMIT changed();
    Q_EMIT saved();
    return {};
}

} // namespace bosun
