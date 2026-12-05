// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

// The strict check of an SVG texture of a `*.keys-fx` effect (docs/KEYS_FX.md, "SVG textures"). An SVG file is the textbook case of an image that is also a
// program (scripts, event handlers, foreignObject, external references, entities, animation...), and a texture comes from somebody else, so it is UNTRUSTED
// data (AGENTS.md): it is accepted ONLY if EVERYTHING in it is on a short list of what is known to be harmless, and one thing off the list REFUSES THE WHOLE
// TEXTURE. Nothing is cleaned, rewritten or half-read, and the bytes that were checked are the bytes that are kept.
//
// This is a closed list, not a list of what is forbidden:
//   - elements: svg (the root), g, defs, linearGradient, radialGradient, stop, rect, circle, ellipse, line, polyline, polygon, path. Each only where it makes sense
//     (the children of defs are gradients, those of a gradient are stops, a shape has no child).
//   - attributes: a short list per element, each with its own grammar (numbers, colours, a few words, a list of transforms, path data without arcs). No `style`,
//     no `class`, no `href` or `xlink:href`, no `on...`, no namespace prefix, no `data-`, no editor metadata.
//   - colours: none, #rgb, #rrggbb, and url(#id) of a gradient of the same texture. Nothing else (no named colour, no rgb(), no currentColor, no other url()).
//   - the document: one root element, ASCII only, no XML declaration, DOCTYPE, comment, CDATA or processing instruction, no entity (`&` is refused anywhere),
//     no text between the elements.
//   - the size: at most MaxSvgTextureBytes, 8 levels, 500 elements, 30000 numbers.
// The check is pure (the bytes are given, nothing is opened, logged or kept) and fuzzed (fuzz/fuzz_svg_texture.cpp).
namespace galleon::keyboard {

inline constexpr std::size_t MaxSvgTextureBytes = 128U * 1024U; // one texture; the file allows 128 KiB for all of them
inline constexpr std::size_t MaxSvgDepth = 8;
inline constexpr std::size_t MaxSvgElements = 500;
inline constexpr std::size_t MaxSvgNumbers = 30000;
inline constexpr std::size_t MaxSvgAttributeBytes = 32U * 1024U;

enum class SvgTextureError : std::uint8_t {
    Ok,
    Empty,
    TooBig,
    BadCharacter,       // anything but printable ASCII and space, tab and line breaks (so no byte of UTF-8, no control character)
    ForbiddenMarkup,    // an XML declaration, DOCTYPE, comment, CDATA section or processing instruction
    Entity,             // `&`, anywhere
    TextContent,        // text between the elements
    Malformed,          // the tags are not well formed, or there is more than the one root element
    NotSvg,             // the root is not an svg element, or it has no usable viewBox
    ElementNotAllowed,  // an element that is not on the list (script, foreignObject, image, use, style, text, animate, set, ...)
    ElementMisplaced,   // an element of the list where it may not be
    Namespace,          // a name with a prefix (inkscape:, xlink:, sodipodi:, ...)
    AttributeNotAllowed,
    EventAttribute,     // on...
    ExternalReference,  // href, xlink:href, a url() that is not url(#id), @import
    DuplicateAttribute,
    BadValue,           // an attribute whose value does not follow the grammar of that attribute
    UnknownReference,   // url(#id) of something that is not a gradient of the texture, or an id used twice
    TooDeep,
    TooManyElements,
    TooManyNumbers
};

struct SvgTextureCheck
{
    SvgTextureError error = SvgTextureError::Ok;
    [[nodiscard]] bool ok() const { return error == SvgTextureError::Ok; }
};

// `Ok` only when the whole texture is on the list. Pure, bounded in time and memory by MaxSvgTextureBytes.
[[nodiscard]] SvgTextureCheck checkSvgTexture(std::string_view svg);

// A short English reason for a person (and for the logs: it never carries any part of the texture).
[[nodiscard]] const char *svgTextureErrorText(SvgTextureError error);

} // namespace galleon::keyboard
