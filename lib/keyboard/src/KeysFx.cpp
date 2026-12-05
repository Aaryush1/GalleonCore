// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "galleon/keyboard/KeysFx.h"

#include "galleon/keyboard/SvgTexture.h"

#include <algorithm>
#include <cmath>

namespace galleon::keyboard {
namespace {

std::uint8_t mixChannel(std::uint8_t from, std::uint8_t to, double share)
{
    const double value = from + (static_cast<double>(to) - from) * share;
    return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
}

Rgb mix(Rgb from, Rgb to, double share)
{
    return {mixChannel(from.red, to.red, share), mixChannel(from.green, to.green, share), mixChannel(from.blue, to.blue, share)};
}

} // namespace

bool isValidKeysFxName(const std::string &name)
{
    return !name.empty() && name.size() <= MaxKeysFxNameBytes
           && std::ranges::all_of(name, [](char c) { return c >= 0x20 && c <= 0x7E; });
}

bool isValidKeysFxTextureId(const std::string &id)
{
    return !id.empty() && id.size() <= MaxKeysFxTextureIdBytes
           && std::ranges::all_of(id, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

namespace {

// The textures: how many, how big together, a valid unique id each, each one passing the strict SVG check, and every keyframe naming one that exists.
KeysFxCheck checkTextures(const KeysFx &effect)
{
    if (effect.textures.size() > MaxKeysFxTextures)
        return {KeysFxError::TooManyTextures, MaxKeysFxTextures};
    std::size_t bytes = 0;
    for (const KeysFxTexture &texture : effect.textures)
        bytes += texture.svg.size();
    if (bytes > MaxKeysFxTextureBytes)
        return {KeysFxError::TexturesTooBig, 0};
    for (std::size_t i = 0; i < effect.textures.size(); ++i) {
        const KeysFxTexture &texture = effect.textures[i];
        const bool repeated = std::ranges::any_of(effect.textures.begin(), effect.textures.begin() + static_cast<std::ptrdiff_t>(i),
                                                  [&](const KeysFxTexture &earlier) { return earlier.id == texture.id; });
        if (!isValidKeysFxTextureId(texture.id) || repeated)
            return {KeysFxError::BadTextureId, i};
        if (!checkSvgTexture(texture.svg).ok())
            return {KeysFxError::BadTexture, i};
    }
    for (std::size_t i = 0; i < effect.keyframes.size(); ++i) {
        const std::string &wanted = effect.keyframes[i].texture;
        if (!wanted.empty() && std::ranges::none_of(effect.textures, [&](const KeysFxTexture &texture) { return texture.id == wanted; }))
            return {KeysFxError::UnknownTexture, i};
    }
    return {};
}

} // namespace

KeysFxCheck check(const KeysFx &effect)
{
    if (!isValidKeysFxName(effect.name))
        return {KeysFxError::BadName, 0};
    if (!(effect.duration > 0.0) || effect.duration > MaxKeysFxSeconds) // also refuses NaN
        return {KeysFxError::BadDuration, 0};
    if (effect.keyframes.empty())
        return {KeysFxError::NoKeyframes, 0};
    if (effect.keyframes.size() > MaxKeysFxKeyframes)
        return {KeysFxError::TooManyKeyframes, MaxKeysFxKeyframes};
    if (effect.keyframes.front().at != 0.0)
        return {KeysFxError::FirstKeyframeNotAtZero, 0};
    for (std::size_t i = 0; i < effect.keyframes.size(); ++i) {
        const double at = effect.keyframes[i].at;
        if (!(at >= 0.0) || (i > 0 && !(at > effect.keyframes[i - 1].at)))
            return {KeysFxError::KeyframesNotInOrder, i};
        if (at > effect.duration)
            return {KeysFxError::KeyframeAfterTheEnd, i};
    }
    if (effect.instructions.size() > MaxKeysFxInstructions)
        return {KeysFxError::TooManyInstructions, MaxKeysFxInstructions};
    for (std::size_t i = 0; i < effect.instructions.size(); ++i) {
        if (effect.instructions[i].reaction == KeysFxReaction::Ripple && !isValidRippleSettings(effect.instructions[i].ripple))
            return {KeysFxError::BadRipple, i};
    }
    return checkTextures(effect);
}

Rgb keysFxColourAt(const KeysFx &effect, double seconds)
{
    if (check(effect).error != KeysFxError::Ok)
        return {};
    double time = std::isfinite(seconds) && seconds > 0.0 ? seconds : 0.0;
    time = effect.loop ? std::fmod(time, effect.duration) : std::min(time, effect.duration);
    // the last keyframe that has started
    std::size_t current = 0;
    while (current + 1 < effect.keyframes.size() && effect.keyframes[current + 1].at <= time)
        ++current;
    const KeysFxKeyframe &from = effect.keyframes[current];
    if (from.blend == KeysFxBlend::Step)
        return from.colour;
    const bool last = current + 1 == effect.keyframes.size();
    if (last && !effect.loop)
        return from.colour; // nothing to fade to: the colour is held
    const KeysFxKeyframe &to = last ? effect.keyframes.front() : effect.keyframes[current + 1];
    const double end = last ? effect.duration : to.at;
    const double length = end - from.at;
    if (!(length > 0.0))
        return from.colour; // the last keyframe is at the very end: nothing is left to fade through
    return mix(from.colour, to.colour, std::clamp((time - from.at) / length, 0.0, 1.0));
}

Appearance withKeysFxColour(const Appearance &shown, Rgb colour)
{
    Appearance result = shown;
    result.base = BaseType::Uniform;
    result.colour = colour;
    result.rainbowSpeed = 0;
    return result;
}

std::vector<KeysFxLayer> keysFxLayers(const KeysFx &effect)
{
    std::vector<KeysFxLayer> layers;
    bool glow = false;
    bool ripple = false;
    for (const KeysFxInstruction &instruction : effect.instructions) {
        bool &seen = instruction.reaction == KeysFxReaction::Ripple ? ripple : glow;
        if (seen)
            continue;
        seen = true;
        KeysFxLayer layer;
        layer.colour = instruction.colour;
        if (instruction.reaction == KeysFxReaction::Ripple)
            layer.ripple = instruction.ripple;
        layers.push_back(layer);
    }
    return layers;
}

} // namespace galleon::keyboard
