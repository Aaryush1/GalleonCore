// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "galleon/keyboard/KeysFx.h"

#include "galleon/keyboard/SvgImage.h"
#include "galleon/keyboard/SvgTexture.h"

#include <algorithm>
#include <cmath>
#include <optional>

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

KeysFxSegment keysFxSegmentAt(const KeysFx &effect, double seconds)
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
        return {current, current, 0.0};
    const bool last = current + 1 == effect.keyframes.size();
    if (last && !effect.loop)
        return {current, current, 0.0}; // nothing to fade to: the colour is held
    const std::size_t next = last ? 0 : current + 1;
    const double end = last ? effect.duration : effect.keyframes[next].at;
    const double length = end - from.at;
    if (!(length > 0.0))
        return {current, current, 0.0}; // the last keyframe is at the very end: nothing is left to fade through
    const double share = std::clamp((time - from.at) / length, 0.0, 1.0);
    // A fade that involves a picture eases in and out (smoothstep), so the pictures do not start and stop moving abruptly at each keyframe; a fade of
    // plain colours stays a straight line, as it always was.
    const bool picture = !from.texture.empty() || !effect.keyframes[next].texture.empty();
    return {current, next, picture ? share * share * (3.0 - 2.0 * share) : share};
}

Rgb keysFxColourAt(const KeysFx &effect, double seconds)
{
    if (check(effect).error != KeysFxError::Ok)
        return {};
    const KeysFxSegment segment = keysFxSegmentAt(effect, seconds);
    const Rgb from = effect.keyframes[segment.from].colour;
    return segment.from == segment.to ? from : mix(from, effect.keyframes[segment.to].colour, segment.share);
}

Appearance withKeysFxColour(const Appearance &shown, Rgb colour)
{
    Appearance result = shown;
    result.base = BaseType::Uniform;
    result.colour = colour;
    result.rainbowSpeed = 0;
    return result;
}

namespace {

// The place of a LED over the picture of a texture: the box of every LED stretched to the picture (0 to 1 each way); a keyboard with one row or one column
// of LEDs puts them in the middle.
struct Box
{
    double lowX = 0.0;
    double lowY = 0.0;
    double spanX = 0.0;
    double spanY = 0.0;
};

Box boxOf(std::span<const LedPosition> positions)
{
    Box box;
    if (positions.empty())
        return box;
    double highX = positions.front().x;
    double highY = positions.front().y;
    box.lowX = highX;
    box.lowY = highY;
    for (const LedPosition &position : positions) {
        box.lowX = std::min(box.lowX, position.x);
        box.lowY = std::min(box.lowY, position.y);
        highX = std::max(highX, position.x);
        highY = std::max(highY, position.y);
    }
    box.spanX = highX - box.lowX;
    box.spanY = highY - box.lowY;
    return box;
}

std::uint8_t channelOver(double source, double below, double alpha)
{
    return static_cast<std::uint8_t>(std::clamp(std::lround(source * alpha + below * (1.0 - alpha)), 0L, 255L));
}

// A keyframe's colours: its colour on every LED, and its texture (if it names one) over it where the texture draws something.
KeysFxLedColours lookOf(const KeysFxKeyframe &frame, const std::vector<SvgPixel> &pixels, std::span<const LedPosition> positions)
{
    KeysFxLedColours colours;
    colours.fill(frame.colour);
    for (std::size_t k = 0; k < pixels.size() && k < positions.size(); ++k) {
        const std::uint16_t led = positions[k].led;
        if (led >= LiveLedCount)
            continue;
        const SvgPixel &pixel = pixels[k];
        colours.at(led) = {channelOver(pixel.red, frame.colour.red, pixel.alpha), channelOver(pixel.green, frame.colour.green, pixel.alpha),
                           channelOver(pixel.blue, frame.colour.blue, pixel.alpha)};
    }
    return colours;
}

// What a texture draws at each LED, in the order of `positions`. This is the costly part, so it is done once per texture and not once per keyframe.
std::vector<SvgPixel> pixelsOf(const std::optional<SvgImage> &image, std::span<const LedPosition> positions, const Box &box)
{
    std::vector<SvgPixel> pixels;
    if (!image)
        return pixels;
    pixels.reserve(positions.size());
    for (const LedPosition &position : positions) {
        const double u = box.spanX > 0.0 ? (position.x - box.lowX) / box.spanX : 0.5;
        const double v = box.spanY > 0.0 ? (position.y - box.lowY) / box.spanY : 0.5;
        pixels.push_back(image->sample(u, v));
    }
    return pixels;
}

} // namespace

std::optional<std::vector<KeysFxLedColours>> keysFxLooks(const KeysFx &effect, std::span<const LedPosition> positions)
{
    if (check(effect).error != KeysFxError::Ok || positions.empty())
        return std::nullopt;
    if (std::ranges::none_of(effect.keyframes, [](const KeysFxKeyframe &frame) { return !frame.texture.empty(); }))
        return std::nullopt;
    const Box box = boxOf(positions);
    // one set of pixels per texture, worked out only if a keyframe names it
    std::vector<std::vector<SvgPixel>> drawn(effect.textures.size());
    std::vector<bool> done(effect.textures.size(), false);
    const std::vector<SvgPixel> nothing;
    std::vector<KeysFxLedColours> looks;
    looks.reserve(effect.keyframes.size());
    for (const KeysFxKeyframe &frame : effect.keyframes) {
        const std::vector<SvgPixel> *pixels = &nothing;
        for (std::size_t i = 0; i < effect.textures.size() && !frame.texture.empty(); ++i) {
            if (effect.textures[i].id != frame.texture)
                continue;
            if (!done[i]) {
                drawn[i] = pixelsOf(SvgImage::parse(effect.textures[i].svg), positions, box);
                done[i] = true;
            }
            pixels = &drawn[i];
        }
        looks.push_back(lookOf(frame, *pixels, positions));
    }
    return looks;
}

KeysFxLedColours keysFxLedColoursAt(const KeysFx &effect, std::span<const KeysFxLedColours> looks, double seconds)
{
    KeysFxLedColours colours{};
    if (looks.size() != effect.keyframes.size() || looks.empty())
        return colours;
    const KeysFxSegment segment = keysFxSegmentAt(effect, seconds);
    colours = looks[segment.from];
    if (segment.from == segment.to)
        return colours;
    const KeysFxLedColours &to = looks[segment.to];
    for (std::size_t led = 0; led < LiveLedCount; ++led)
        colours.at(led) = mix(colours.at(led), to.at(led), segment.share);
    return colours;
}

Appearance withKeysFxLedColours(const Appearance &shown, const KeysFxLedColours &colours)
{
    Appearance result = shown;
    result.base = BaseType::Texture;
    result.perLed = colours;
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
