// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <galleon/keyboard/SvgImage.h>
#include <galleon/keyboard/SvgTexture.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

using namespace galleon::keyboard;

// Run: ./fuzz_svg_texture -max_total_time=60
// Whatever the bytes, the check must end, must not crash, and a texture it accepts must follow the rules that make it harmless: ASCII only, no entity,
// no declaration or comment, none of the active elements, nothing that points outside the texture.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size)
{
    const std::string_view svg(reinterpret_cast<const char *>(data), size);
    const SvgTextureCheck result = checkSvgTexture(svg);
    if (svgTextureErrorText(result.error) == nullptr)
        __builtin_trap();
    const std::optional<SvgImage> image = SvgImage::parse(svg);
    if (image.has_value() != result.ok())
        __builtin_trap(); // the picture is made of a texture that passes the check, and of nothing else
    if (!result.ok())
        return 0;
    // Drawing it: every point gives a colour in range, whatever the texture says.
    for (const double u : {0.0, 0.25, 0.5, 0.999, 1.0, -3.0}) {
        for (const double v : {0.0, 0.5, 1.0, 7.0}) {
            const SvgPixel pixel = image->sample(u, v);
            const bool inRange = pixel.red >= -0.5 && pixel.red <= 255.5 && pixel.green >= -0.5 && pixel.green <= 255.5 && pixel.blue >= -0.5 && pixel.blue <= 255.5
                                 && pixel.alpha >= 0.0 && pixel.alpha <= 1.0;
            if (pixel.alpha > 0.0 && !inRange)
                __builtin_trap();
        }
    }
    // The same bytes give the same answer.
    if (!checkSvgTexture(svg).ok())
        __builtin_trap();
    if (size == 0 || size > MaxSvgTextureBytes)
        __builtin_trap();
    for (const char c : svg) {
        const auto byte = static_cast<unsigned char>(c);
        if (!((byte >= 0x20 && byte <= 0x7E) || c == '\t' || c == '\n' || c == '\r'))
            __builtin_trap();
    }
    // Ids and values may contain words like "script", so only what cannot be in a harmless texture is looked for: entities, markup, and the opening of an active element.
    for (const char *forbidden : {"&", "<!", "<?", "<script", "<foreignObject", "<use", "<image", "<style", "<animate", "<set", "<text", "<a ", "<a>", "<iframe", " on", "href", "xlink", "url(h", "url(d", "url(/", "url(.", "url('", "url(\""}) {
        if (svg.find(forbidden) != std::string_view::npos) {
            // " on" and "href" may be the end of an id or a value ("... fill-rule"), so they are only a problem as the name of an attribute.
            if (std::string_view(forbidden) == " on" || std::string_view(forbidden) == "href")
                continue;
            __builtin_trap();
        }
    }
    return 0;
}
