// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "KeysFxEdit.h"

#include "GameKeysConfig.h"

#include <algorithm>
#include <cmath>

namespace galleond {

namespace {

using galleon::keyboard::KeysFx;
using galleon::keyboard::KeysFxBlend;
using galleon::keyboard::KeysFxError;
using galleon::keyboard::KeysFxInstruction;
using galleon::keyboard::KeysFxKeyframe;
using galleon::keyboard::KeysFxReaction;
using galleon::keyboard::RippleSettings;

double tenth(double seconds)
{
    return std::round(seconds * 10.0) / 10.0; // the double nearest to a tenth, so that 5.6 is written as 5.6
}

bool isNumber(double value)
{
    return std::isfinite(value);
}

KeysFxInstruction *firstOf(KeysFx &effect, KeysFxReaction reaction)
{
    const auto found = std::ranges::find_if(effect.instructions, [reaction](const KeysFxInstruction &i) { return i.reaction == reaction; });
    return found == effect.instructions.end() ? nullptr : &*found;
}

} // namespace

QString setKeysFxName(KeysFx &effect, const std::string &name)
{
    if (!galleon::keyboard::isValidKeysFxName(name))
        return QStringLiteral("the name must be 1 to %1 plain letters, digits, spaces or signs (no accents)").arg(galleon::keyboard::MaxKeysFxNameBytes);
    effect.name = name;
    return {};
}

QString setKeysFxDuration(KeysFx &effect, double seconds)
{
    if (!isNumber(seconds))
        return QStringLiteral("the duration is not a number");
    const double rounded = tenth(seconds);
    if (rounded <= 0.0 || rounded > galleon::keyboard::MaxKeysFxSeconds)
        return QStringLiteral("the duration must be more than 0 and at most %1 seconds").arg(galleon::keyboard::MaxKeysFxSeconds);
    if (!effect.keyframes.empty() && rounded < effect.keyframes.back().at)
        return QStringLiteral("the duration cannot end before the last keyframe (%1 s)").arg(effect.keyframes.back().at);
    effect.duration = rounded;
    return {};
}

QString setKeysFxLoop(KeysFx &effect, bool loop)
{
    effect.loop = loop;
    return {};
}

QString addKeysFxKeyframe(KeysFx &effect)
{
    if (effect.keyframes.size() >= galleon::keyboard::MaxKeysFxKeyframes)
        return QStringLiteral("an effect has at most %1 keyframes").arg(galleon::keyboard::MaxKeysFxKeyframes);
    KeysFxKeyframe next;
    double at = 0.0;
    if (!effect.keyframes.empty()) {
        next = effect.keyframes.back();
        at = effect.keyframes.back().at + 1.0;
    }
    if (at > effect.duration)
        at = effect.duration;
    if (!effect.keyframes.empty() && at <= effect.keyframes.back().at)
        return QStringLiteral("there is no room after the last keyframe: make the effect longer first");
    next.at = tenth(at);
    next.blend = KeysFxBlend::Step;
    effect.keyframes.push_back(next);
    return {};
}

QString removeKeysFxKeyframe(KeysFx &effect, std::size_t index)
{
    if (index == 0)
        return QStringLiteral("the first keyframe is the start of the effect: it stays");
    if (index >= effect.keyframes.size())
        return QStringLiteral("there is no such keyframe");
    effect.keyframes.erase(effect.keyframes.begin() + static_cast<std::ptrdiff_t>(index));
    return {};
}

QString setKeysFxKeyframeTime(KeysFx &effect, std::size_t index, double seconds)
{
    if (index == 0)
        return QStringLiteral("the first keyframe is always at 0");
    if (index >= effect.keyframes.size())
        return QStringLiteral("there is no such keyframe");
    if (!isNumber(seconds))
        return QStringLiteral("the time is not a number");
    const double rounded = tenth(seconds);
    const double before = effect.keyframes[index - 1].at;
    const double after = index + 1 < effect.keyframes.size() ? effect.keyframes[index + 1].at : effect.duration + KeysFxTimeStep;
    if (rounded <= before)
        return QStringLiteral("a keyframe comes after the one before it (%1 s)").arg(before);
    if (index + 1 < effect.keyframes.size() && rounded >= after)
        return QStringLiteral("a keyframe comes before the one after it (%1 s)").arg(after);
    if (rounded > effect.duration)
        return QStringLiteral("a keyframe cannot be after the end of the effect (%1 s)").arg(effect.duration);
    effect.keyframes[index].at = rounded;
    return {};
}

QString setKeysFxKeyframeColour(KeysFx &effect, std::size_t index, const QString &colour)
{
    if (index >= effect.keyframes.size())
        return QStringLiteral("there is no such keyframe");
    const auto parsed = parseGameColour(colour);
    if (!parsed)
        return QStringLiteral("a colour is written #rrggbb");
    effect.keyframes[index].colour = *parsed;
    return {};
}

QString setKeysFxKeyframeFade(KeysFx &effect, std::size_t index, bool fade)
{
    if (index >= effect.keyframes.size())
        return QStringLiteral("there is no such keyframe");
    effect.keyframes[index].blend = fade ? KeysFxBlend::Fade : KeysFxBlend::Step;
    return {};
}

QString setKeysFxGlow(KeysFx &effect, bool on, const QString &colour)
{
    KeysFxInstruction *glow = firstOf(effect, KeysFxReaction::Glow);
    if (!on) {
        if (glow != nullptr)
            effect.instructions.erase(effect.instructions.begin() + (glow - effect.instructions.data()));
        return {};
    }
    const auto parsed = parseGameColour(colour);
    if (!parsed)
        return QStringLiteral("a colour is written #rrggbb");
    if (glow != nullptr) {
        glow->colour = *parsed;
        return {};
    }
    if (effect.instructions.size() >= galleon::keyboard::MaxKeysFxInstructions)
        return QStringLiteral("an effect has at most %1 instructions").arg(galleon::keyboard::MaxKeysFxInstructions);
    KeysFxInstruction added;
    added.reaction = KeysFxReaction::Glow;
    added.colour = *parsed;
    effect.instructions.push_back(added);
    return {};
}

QString setKeysFxRipple(KeysFx &effect, bool on, const QString &colour, double speed, double width, double duration)
{
    KeysFxInstruction *ripple = firstOf(effect, KeysFxReaction::Ripple);
    if (!on) {
        if (ripple != nullptr)
            effect.instructions.erase(effect.instructions.begin() + (ripple - effect.instructions.data()));
        return {};
    }
    const auto parsed = parseGameColour(colour);
    if (!parsed)
        return QStringLiteral("a colour is written #rrggbb");
    RippleSettings settings;
    settings.speed = speed;
    settings.width = width;
    settings.duration = duration;
    if (!galleon::keyboard::isValidRippleSettings(settings))
        return QStringLiteral("the ripple needs a speed of %1 to %2 mm/s, a width of %3 to %4 mm that is at least a tenth of the speed, and %5 to %6 seconds")
            .arg(galleon::keyboard::MinRippleSpeed).arg(galleon::keyboard::MaxRippleSpeed).arg(galleon::keyboard::MinRippleWidth)
            .arg(galleon::keyboard::MaxRippleWidth).arg(galleon::keyboard::MinRippleSeconds).arg(galleon::keyboard::MaxRippleSeconds);
    if (ripple != nullptr) {
        ripple->colour = *parsed;
        ripple->ripple = settings;
        return {};
    }
    if (effect.instructions.size() >= galleon::keyboard::MaxKeysFxInstructions)
        return QStringLiteral("an effect has at most %1 instructions").arg(galleon::keyboard::MaxKeysFxInstructions);
    KeysFxInstruction added;
    added.reaction = KeysFxReaction::Ripple;
    added.colour = *parsed;
    added.ripple = settings;
    effect.instructions.push_back(added);
    return {};
}

QString keysFxProblem(const KeysFx &effect)
{
    switch (galleon::keyboard::check(effect).error) {
    case KeysFxError::Ok: return {};
    case KeysFxError::BadName: return QStringLiteral("the name is not valid");
    case KeysFxError::BadDuration: return QStringLiteral("the duration is not valid");
    case KeysFxError::NoKeyframes: return QStringLiteral("there is no keyframe");
    case KeysFxError::TooManyKeyframes: return QStringLiteral("there are too many keyframes");
    case KeysFxError::FirstKeyframeNotAtZero: return QStringLiteral("the first keyframe must be at 0");
    case KeysFxError::KeyframesNotInOrder: return QStringLiteral("the keyframes are not in order");
    case KeysFxError::KeyframeAfterTheEnd: return QStringLiteral("a keyframe is after the end of the effect");
    case KeysFxError::TooManyInstructions: return QStringLiteral("there are too many instructions");
    case KeysFxError::BadRipple: return QStringLiteral("the settings of a ripple are not valid");
    case KeysFxError::TooManyTextures: return QStringLiteral("there are too many textures");
    case KeysFxError::TexturesTooBig: return QStringLiteral("the textures are too big together");
    case KeysFxError::BadTextureId: return QStringLiteral("the name of a texture is not valid");
    case KeysFxError::BadTexture: return QStringLiteral("a texture is not accepted");
    case KeysFxError::UnknownTexture: return QStringLiteral("a keyframe names a texture that does not exist");
    }
    return QStringLiteral("the effect is not valid");
}

} // namespace galleond
