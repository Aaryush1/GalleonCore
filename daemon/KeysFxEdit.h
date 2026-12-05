// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <galleon/keyboard/KeysFx.h>

#include <QString>

#include <cstddef>
#include <string>

namespace galleond {

// The changes the effect editor of Bosun makes to a `*.keys-fx` effect (docs/KEYS_FX.md), one at a time, as PURE functions on the effect: what to refuse and what to keep is
// decided here, and tested without a window. Each returns "" when done, else why not (for a person to read), and a refused change leaves the effect as it was. The
// editor only ever builds effects that the strict reader would accept: a value that would break a rule of the format is refused when it is typed, not when the file
// is saved, and keysFxProblem() says what is wrong with an effect that was read from a file and does not pass check().
//
// Times are in seconds and are rounded to a tenth. The first keyframe is always at 0. A keyframe is changed or removed by its place in the list, which is also its
// order in time. An effect has at most one glow and one ripple that the editor changes (the first of each kind, which is what galleond plays, KeysFx.h); any other
// instruction of the file is kept as it is.
inline constexpr double KeysFxTimeStep = 0.1;

[[nodiscard]] QString setKeysFxName(galleon::keyboard::KeysFx &effect, const std::string &name);
// More than 0 and at most MaxKeysFxSeconds, and not before the last keyframe.
[[nodiscard]] QString setKeysFxDuration(galleon::keyboard::KeysFx &effect, double seconds);
[[nodiscard]] QString setKeysFxLoop(galleon::keyboard::KeysFx &effect, bool loop);
// A keyframe after the last one: one second later if there is room before the end, else at the end if the last one is not already there. It starts as a copy of the
// last one (its colour, a step). Refused with no room (the last keyframe is at the end) or at MaxKeysFxKeyframes.
[[nodiscard]] QString addKeysFxKeyframe(galleon::keyboard::KeysFx &effect);
// Never the first (it is the start of the effect), and the last one standing stays.
[[nodiscard]] QString removeKeysFxKeyframe(galleon::keyboard::KeysFx &effect, std::size_t index);
// Never the first; strictly between its neighbours and not after the end.
[[nodiscard]] QString setKeysFxKeyframeTime(galleon::keyboard::KeysFx &effect, std::size_t index, double seconds);
[[nodiscard]] QString setKeysFxKeyframeColour(galleon::keyboard::KeysFx &effect, std::size_t index, const QString &colour);
// True: the colour fades into the next keyframe (and, on the last one, back into the first when the effect loops); false: it holds until the next keyframe.
[[nodiscard]] QString setKeysFxKeyframeFade(galleon::keyboard::KeysFx &effect, std::size_t index, bool fade);
// The first glow of the effect: switched on (added at the end of the instructions, with this colour, or changed) or off (removed).
[[nodiscard]] QString setKeysFxGlow(galleon::keyboard::KeysFx &effect, bool on, const QString &colour);
// The first ripple of the effect, with its settings (Ripple.h: speed, width, duration; the width at least a tenth of the speed). Off removes it.
[[nodiscard]] QString setKeysFxRipple(galleon::keyboard::KeysFx &effect, bool on, const QString &colour, double speed, double width, double duration);

// The id a texture takes from the name of the file it came from: its letters and digits in lower case, other runs of characters as one "-", at most
// MaxKeysFxTextureIdBytes, "texture" when nothing is left; and not one of `taken` (a number is added). Pure.
[[nodiscard]] std::string keysFxTextureIdFor(const std::string &fileName, const galleon::keyboard::KeysFx &effect);
// Adds an SVG texture. It must pass checkSvgTexture (the reason is given in words), the effect must have room (MaxKeysFxTextures, MaxKeysFxTextureBytes), and the id
// is made by keysFxTextureIdFor. `id`, when given, receives the id it was given.
[[nodiscard]] QString addKeysFxTexture(galleon::keyboard::KeysFx &effect, const std::string &fileName, const std::string &svg, std::string *id = nullptr);
// Removes a texture, only if no keyframe shows it (the first one that does is named): a picture is never taken away from under a colour silently.
[[nodiscard]] QString removeKeysFxTexture(galleon::keyboard::KeysFx &effect, std::size_t index);
// The texture a keyframe shows over its colour: the id of a texture of the effect, or "" for none.
[[nodiscard]] QString setKeysFxKeyframeTexture(galleon::keyboard::KeysFx &effect, std::size_t index, const std::string &id);

// "" when the effect passes check(), else what is wrong, in words.
[[nodiscard]] QString keysFxProblem(const galleon::keyboard::KeysFx &effect);

} // namespace galleond
