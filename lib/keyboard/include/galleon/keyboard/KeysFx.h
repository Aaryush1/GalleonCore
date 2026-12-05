// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include "galleon/keyboard/Appearance.h"
#include "galleon/keyboard/Ripple.h"

#include <cstddef>
#include <cstdint>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// The model of a `*.keys-fx` effect file (docs/KEYS_FX.md, "Rules of the format"): a base colour that changes with time, a few reactions and, from version 2,
// up to MaxKeysFxTextures SVG textures (checkSvgTexture, SvgTexture.h) that keyframes may name.
// This file is the PURE MODEL: what an effect is, its limits, its checks, and what colour the base has at a given time. Reading a file and playing it are
// elsewhere (daemon/KeysFxFile.h, and the lighting later). Nothing here reads, sends, saves or logs anything.
//
// What the privacy rules of AGENTS.md ("Security and privacy by design") make of this:
//   - An effect is DECLARATIVE DATA. It holds colours, times and the settings of a few built-in reactions; no script, no expression, no executable of any
//     kind. A texture is an SVG on a closed list of harmless elements and attributes, checked as a whole (SvgTexture.h); galleond interprets it.
//   - A reaction says "when a key goes down, do this" (rule 2: a behaviour is requested). The effect NEVER receives which key was pressed, in what order
//     or how often, and nothing in the model can hold such a thing.
//   - The limits are PER FILE and any excess refuses the file as a whole: it is never cleaned or corrected (rule: external data is untrusted). They keep a
//     file that is damaged or made to hurt from growing without limit in memory or in time.
namespace galleon::keyboard {

inline constexpr std::size_t MaxKeysFxFileBytes = 256U * 1024U; // the whole file (the later SVG textures included)
inline constexpr std::size_t MaxKeysFxKeyframes = 64;           // in total for the file, not per track
inline constexpr std::size_t MaxKeysFxInstructions = 32;        // in total for the file
inline constexpr double MaxKeysFxSeconds = 60.0;                // the longest timeline
inline constexpr std::size_t MaxKeysFxNameBytes = 64;
inline constexpr std::size_t MaxKeysFxTextures = 4;
inline constexpr std::size_t MaxKeysFxTextureBytes = 128U * 1024U; // all the textures of the file together, inside the 256 KiB of the file
inline constexpr std::size_t MaxKeysFxTextureIdBytes = 16;

// How the colour goes from a keyframe to the next one. A fade is a mode of the passage: it creates no keyframe.
enum class KeysFxBlend : std::uint8_t { Step, Fade };

struct KeysFxKeyframe
{
    // A constructor and not an aggregate, so that the many `{at, colour, blend}` of the code and the tests need no fourth value.
    explicit KeysFxKeyframe() = default;
    KeysFxKeyframe(double atSeconds, Rgb withColour, KeysFxBlend withBlend = KeysFxBlend::Step, std::string withTexture = {})
        : at(atSeconds), colour(withColour), blend(withBlend), texture(std::move(withTexture))
    {
    }

    double at = 0.0; // seconds from the start of the effect
    Rgb colour;
    KeysFxBlend blend = KeysFxBlend::Step; // how the colour leaves this keyframe
    std::string texture;                   // the id of one of the textures of the effect, or empty for none; `colour` stays the fallback

    friend bool operator==(const KeysFxKeyframe &, const KeysFxKeyframe &) = default;
};

// What a key press makes the keyboard do. The two reactions that exist (ReactiveGlow.h, Ripple.h); the file only chooses one and its settings.
enum class KeysFxReaction : std::uint8_t { Glow, Ripple };

// One rule that does not depend on time: "when a key goes down: <reaction> in <colour>". `ripple` is only used by the Ripple reaction.
struct KeysFxInstruction
{
    KeysFxReaction reaction = KeysFxReaction::Glow;
    Rgb colour;
    RippleSettings ripple;

    friend bool operator==(const KeysFxInstruction &, const KeysFxInstruction &) = default;
};

// An SVG texture: an id of the file (1 to MaxKeysFxTextureIdBytes of a-z, 0-9 and "-", unique) and the SVG text, which passes checkSvgTexture.
struct KeysFxTexture
{
    std::string id;
    std::string svg;

    friend bool operator==(const KeysFxTexture &, const KeysFxTexture &) = default;
};

struct KeysFx
{
    std::string name;     // 1 to MaxKeysFxNameBytes printable ASCII characters; never a path or an author's name
    double duration = 1.0; // seconds, more than 0 and at most MaxKeysFxSeconds
    bool loop = true;      // after `duration` it starts again; else it holds its last colour
    std::vector<KeysFxKeyframe> keyframes;
    std::vector<KeysFxInstruction> instructions;
    std::vector<KeysFxTexture> textures;

    friend bool operator==(const KeysFx &, const KeysFx &) = default;
};

enum class KeysFxError : std::uint8_t {
    Ok,
    BadName,                // empty, longer than MaxKeysFxNameBytes, or not printable ASCII
    BadDuration,            // not more than 0, more than MaxKeysFxSeconds, or not a number
    NoKeyframes,
    TooManyKeyframes,
    FirstKeyframeNotAtZero,
    KeyframesNotInOrder,    // not strictly increasing (also a time that is not a number)
    KeyframeAfterTheEnd,    // a keyframe later than `duration`
    TooManyInstructions,
    BadRipple,              // the settings of a ripple are not valid (Ripple.h)
    TooManyTextures,
    TexturesTooBig,         // the textures together are more than MaxKeysFxTextureBytes
    BadTextureId,           // the id of a texture is not valid, or is used twice (index: the texture)
    BadTexture,             // a texture does not pass checkSvgTexture (index: the texture)
    UnknownTexture          // a keyframe names a texture the effect does not have (index: the keyframe)
};

struct KeysFxCheck
{
    KeysFxError error = KeysFxError::Ok;
    std::size_t index = 0; // the keyframe or the instruction that was refused, when the error is about one
};

[[nodiscard]] bool isValidKeysFxName(const std::string &name);
[[nodiscard]] bool isValidKeysFxTextureId(const std::string &id);

// Whether the effect can be used. The first problem found is the one given. Pure.
[[nodiscard]] KeysFxCheck check(const KeysFx &effect);

// The base colour `seconds` after the effect started. With `loop` the time wraps; without it the last colour is held. A fade goes in a straight line
// in each channel from a keyframe to the next one (the last one fades towards the first when the effect loops); a step holds the colour until the next
// keyframe. A time that is negative or not a number counts as 0. An effect that does not pass check() gives black. Pure.
[[nodiscard]] Rgb keysFxColourAt(const KeysFx &effect, double seconds);

// Where `seconds` falls in the keyframes: the keyframe in force (`from`), the one it goes to (`to`) and how far it has gone (`share`, 0 to 1). A step, a held
// last colour and an effect that does not pass check() give from == to and a share of 0. keysFxColourAt and the textured colours both follow it, so a colour
// and a picture change at the same moments. `share` goes in a straight line for plain colours; when either keyframe shows a picture it eases in and
// out (smoothstep), so a fade between pictures is soft at both ends and the last picture fades into the first one as smoothly as the others. Pure.
struct KeysFxSegment
{
    std::size_t from = 0;
    std::size_t to = 0;
    double share = 0.0;
};
[[nodiscard]] KeysFxSegment keysFxSegmentAt(const KeysFx &effect, double seconds);

// One colour for every LED of the live frame, in the order of the frame.
using KeysFxLedColours = std::array<Rgb, LiveLedCount>;

// The picture of each keyframe, LED by LED (one entry per keyframe, in order): the colour of the keyframe, and its texture (SvgImage.h) over it where the
// texture draws something. The textures are stretched over the box of the LEDs (`positions`). Worked out ONCE for an effect, not for each frame: nullopt for
// an effect that does not pass check(), for no position, or when no keyframe names a texture (the colour of keysFxColourAt is then all there is). Pure.
[[nodiscard]] std::optional<std::vector<KeysFxLedColours>> keysFxLooks(const KeysFx &effect, std::span<const LedPosition> positions);

// The colours of every LED `seconds` after the effect started, from the looks of keysFxLooks: the look of the keyframe in force, or a straight mix of two
// looks LED by LED where the effect fades (the fade between two textures). All black for looks that are not one per keyframe. Pure.
[[nodiscard]] KeysFxLedColours keysFxLedColoursAt(const KeysFx &effect, std::span<const KeysFxLedColours> looks, double seconds);

// `shown` with its base replaced by those colours (BaseType::Texture): retouches and level stay, as with withKeysFxColour.
[[nodiscard]] Appearance withKeysFxLedColours(const Appearance &shown, const KeysFxLedColours &colours);

// What the effect makes of the shown appearance at `colour` (the one keysFxColourAt gave): the same appearance with its base replaced by that one colour.
// The retouches and the level stay, so the effect is a moving BASE and nothing else. Pure.
[[nodiscard]] Appearance withKeysFxColour(const Appearance &shown, Rgb colour);

// One layer of reaction drawn when a key goes down: a glow (the key itself lights and fades) when `ripple` is empty, or a ripple with these settings.
struct KeysFxLayer
{
    Rgb colour;
    std::optional<RippleSettings> ripple;

    friend bool operator==(const KeysFxLayer &, const KeysFxLayer &) = default;
};

// The layers an effect asks for, in the order of the file (a later one is drawn over an earlier one): the FIRST glow and the FIRST ripple of the
// instructions, at most two. Further instructions of the same kind pass check() and are ignored, which keeps the work and the memory of the glow bounded
// whatever the file says. Empty for an effect with no instruction: the person's own style stays. This only CHOOSES styles: whether a key press is
// observed at all stays the person's choice in Bosun (AGENTS.md, rule 5); an effect never switches the detection on. Pure.
[[nodiscard]] std::vector<KeysFxLayer> keysFxLayers(const KeysFx &effect);

} // namespace galleon::keyboard
