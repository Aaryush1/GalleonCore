// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>

// What an SVG texture looks like, point by point (docs/KEYS_FX.md, "SVG textures"). A texture is only ever read here AFTER checkSvgTexture accepted it
// (SvgTexture.h): `parse` runs that check again itself and refuses anything it does not accept, so a texture that was not checked cannot be drawn.
// The list of what a texture may hold is short, so the picture is not made with a library: the shapes become polygons, and the colour of one point is
// worked out by going through the shapes in order (the later one is over the earlier one), with the fill, the stroke, the opacities and the gradients.
// A LED of the keyboard is a point, so there is no raster, and the work and the memory are bounded by what the check allows (500 elements, 30000 numbers).
//
// What is simplified, and said so: rounded corners of a rect (rx, ry) are ignored; the focus of a radial gradient (fx, fy) is ignored; the ends and
// joins of a stroke are those of a round stroke; the picture is stretched over the viewBox (preserveAspectRatio is not applied); a group's opacity
// multiplies the opacity of what it holds one by one. Pure: nothing is opened, sent, logged or kept.
namespace galleon::keyboard {

struct SvgPixel
{
    double red = 0.0;   // 0 to 255, not multiplied by the alpha
    double green = 0.0;
    double blue = 0.0;
    double alpha = 0.0; // 0 (nothing is drawn there) to 1
};

class SvgImage
{
public:
    // nullopt when the text does not pass checkSvgTexture (or cannot be made into shapes).
    [[nodiscard]] static std::optional<SvgImage> parse(std::string_view svg);

    // The picture at (u, v), each from 0 to 1 over the whole viewBox (the left and top edges are 0). A point or a value that is not a number is nothing drawn.
    [[nodiscard]] SvgPixel sample(double u, double v) const;

    [[nodiscard]] std::size_t shapeCount() const;

    SvgImage(const SvgImage &) = default;
    SvgImage(SvgImage &&) noexcept = default;
    SvgImage &operator=(const SvgImage &) = default;
    SvgImage &operator=(SvgImage &&) noexcept = default;
    ~SvgImage() = default;

    struct Data;

private:
    explicit SvgImage(std::shared_ptr<const Data> data);
    std::shared_ptr<const Data> m_data;
};

} // namespace galleon::keyboard
