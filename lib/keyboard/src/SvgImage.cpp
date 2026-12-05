// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "galleon/keyboard/SvgImage.h"

#include "SvgNumber.h"
#include "galleon/keyboard/SvgTexture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

namespace galleon::keyboard {

namespace {

constexpr std::size_t NoParent = std::numeric_limits<std::size_t>::max();
constexpr int CurveSteps = 12;   // a Bezier curve becomes this many straight pieces
constexpr int RoundSteps = 48;   // a circle or an ellipse becomes a polygon of this many sides
constexpr double Pi = std::numbers::pi;

struct Point
{
    double x = 0.0;
    double y = 0.0;
};

// x' = a x + c y + e, y' = b x + d y + f
struct Affine
{
    double a = 1.0, b = 0.0, c = 0.0, d = 1.0, e = 0.0, f = 0.0;

    [[nodiscard]] Point apply(Point p) const { return {a * p.x + c * p.y + e, b * p.x + d * p.y + f}; }
    // this after `inner`
    [[nodiscard]] Affine after(const Affine &inner) const
    {
        return {a * inner.a + c * inner.b, b * inner.a + d * inner.b, a * inner.c + c * inner.d, b * inner.c + d * inner.d,
                a * inner.e + c * inner.f + e, b * inner.e + d * inner.f + f};
    }
    [[nodiscard]] std::optional<Affine> inverse() const
    {
        const double det = a * d - b * c;
        if (!(std::fabs(det) > 1.0e-12))
            return std::nullopt;
        return Affine{d / det, -b / det, -c / det, a / det, (c * f - d * e) / det, (b * e - a * f) / det};
    }
};

struct Colour
{
    double red = 0.0;
    double green = 0.0;
    double blue = 0.0;
};

struct Paint
{
    enum class Kind : std::uint8_t { None, Solid, Gradient };
    Kind kind = Kind::None;
    Colour colour;
    std::size_t gradient = 0;
};

struct Length
{
    double value = 0.0;
    bool percent = false;
};

struct Stop
{
    double offset = 0.0;
    Colour colour;
    double opacity = 1.0;
};

enum class Spread : std::uint8_t { Pad, Reflect, Repeat };

struct Gradient
{
    std::string id;
    bool radial = false;
    bool userSpace = false; // gradientUnits="userSpaceOnUse"; else objectBoundingBox
    Spread spread = Spread::Pad;
    std::array<Length, 4> coords{};
    Affine transform;
    std::vector<Stop> stops;
};

struct Subpath
{
    std::vector<Point> points;
    bool closed = false;
};

struct Shape
{
    std::vector<Subpath> subpaths;
    Affine inverse; // from the picture to the coordinates of the shape
    Paint fill;
    Paint stroke;
    double strokeWidth = 1.0;
    double fillOpacity = 1.0;
    double strokeOpacity = 1.0;
    double opacity = 1.0;
    bool evenOdd = false;
    Point low;  // the box of the points, for the gradients of "objectBoundingBox"
    Point high;
};

struct Attribute
{
    std::string_view name;
    std::string_view value;
};

struct RawElement
{
    std::string_view name;
    std::vector<Attribute> attributes;
    std::size_t parent = NoParent;
};

// What the elements below inherit.
struct Style
{
    Affine ctm;
    Paint fill{Paint::Kind::Solid, {}, 0};
    Paint stroke;
    std::string fillUrl;
    std::string strokeUrl;
    double strokeWidth = 1.0;
    double fillOpacity = 1.0;
    double strokeOpacity = 1.0;
    double opacity = 1.0;
    bool evenOdd = false;
};

bool isSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool isLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

std::string_view find(const RawElement &element, std::string_view name)
{
    for (const Attribute &attribute : element.attributes) {
        if (attribute.name == name)
            return attribute.value;
    }
    return {};
}

bool has(const RawElement &element, std::string_view name)
{
    return std::ranges::any_of(element.attributes, [&](const Attribute &attribute) { return attribute.name == name; });
}

double number(const RawElement &element, std::string_view name, double fallback)
{
    const std::string_view text = find(element, name);
    std::size_t i = 0;
    double value = fallback;
    if (!text.empty() && svg::scanNumber(text, i, value))
        return value;
    return fallback;
}

Length length(const RawElement &element, std::string_view name, Length fallback)
{
    const std::string_view text = find(element, name);
    std::size_t i = 0;
    double value = 0.0;
    if (text.empty() || !svg::scanNumber(text, i, value))
        return fallback;
    return {value, i < text.size() && text[i] == '%'};
}

int hexValue(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return c - 'A' + 10;
}

// "#rgb" or "#rrggbb" (the check allows nothing else).
std::optional<Colour> hexColour(std::string_view text)
{
    if (text.size() == 4) {
        return Colour{hexValue(text[1]) * 17.0, hexValue(text[2]) * 17.0, hexValue(text[3]) * 17.0};
    }
    if (text.size() == 7) {
        return Colour{hexValue(text[1]) * 16.0 + hexValue(text[2]), hexValue(text[3]) * 16.0 + hexValue(text[4]), hexValue(text[5]) * 16.0 + hexValue(text[6])};
    }
    return std::nullopt;
}

// The transform attribute, once checked: functions in order, the first one is the outermost.
Affine parseTransform(std::string_view text)
{
    Affine result;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (isSpace(text[i]) || text[i] == ','))
            ++i;
        const std::size_t start = i;
        while (i < text.size() && isLetter(text[i]))
            ++i;
        const std::string_view name = text.substr(start, i - start);
        while (i < text.size() && text[i] != '(')
            ++i;
        ++i;
        std::array<double, 6> v{};
        std::size_t count = 0;
        while (i < text.size() && text[i] != ')') {
            if (isSpace(text[i]) || text[i] == ',') {
                ++i;
                continue;
            }
            double value = 0.0;
            if (!svg::scanNumber(text, i, value) || count >= v.size())
                return Affine{};
            v.at(count++) = value;
        }
        ++i;
        Affine step;
        if (name == "matrix" && count == 6) {
            step = {v[0], v[1], v[2], v[3], v[4], v[5]};
        } else if (name == "translate") {
            step.e = v[0];
            step.f = count > 1 ? v[1] : 0.0;
        } else if (name == "scale") {
            step.a = v[0];
            step.d = count > 1 ? v[1] : v[0];
        } else if (name == "rotate") {
            const double angle = v[0] * Pi / 180.0;
            const double cs = std::cos(angle);
            const double sn = std::sin(angle);
            const double cx = count == 3 ? v[1] : 0.0;
            const double cy = count == 3 ? v[2] : 0.0;
            step = {cs, sn, -sn, cs, cx - cs * cx + sn * cy, cy - sn * cx - cs * cy};
        } else if (name == "skewX") {
            step.c = std::tan(v[0] * Pi / 180.0);
        } else if (name == "skewY") {
            step.b = std::tan(v[0] * Pi / 180.0);
        }
        result = result.after(step);
    }
    return result;
}

// ---- reading the document into elements ----

std::optional<std::vector<RawElement>> readElements(std::string_view text)
{
    std::vector<RawElement> elements;
    std::vector<std::size_t> open;
    std::size_t i = 0;
    while (true) {
        while (i < text.size() && isSpace(text[i]))
            ++i;
        if (i >= text.size())
            break;
        if (text[i] != '<')
            return std::nullopt;
        ++i;
        if (i < text.size() && text[i] == '/') {
            const std::size_t end = text.find('>', i);
            if (end == std::string_view::npos || open.empty())
                return std::nullopt;
            open.pop_back();
            i = end + 1;
            continue;
        }
        RawElement element;
        element.parent = open.empty() ? NoParent : open.back();
        const std::size_t nameStart = i;
        while (i < text.size() && !isSpace(text[i]) && text[i] != '>' && text[i] != '/')
            ++i;
        element.name = text.substr(nameStart, i - nameStart);
        bool selfClosing = false;
        while (true) {
            while (i < text.size() && isSpace(text[i]))
                ++i;
            if (i >= text.size())
                return std::nullopt;
            if (text[i] == '>') {
                ++i;
                break;
            }
            if (text[i] == '/') {
                selfClosing = true;
                i += 2;
                break;
            }
            const std::size_t attributeStart = i;
            while (i < text.size() && text[i] != '=' && !isSpace(text[i]))
                ++i;
            const std::string_view attributeName = text.substr(attributeStart, i - attributeStart);
            while (i < text.size() && (isSpace(text[i]) || text[i] == '='))
                ++i;
            if (i >= text.size() || (text[i] != '"' && text[i] != '\''))
                return std::nullopt;
            const char quote = text[i++];
            const std::size_t end = text.find(quote, i);
            if (end == std::string_view::npos)
                return std::nullopt;
            element.attributes.push_back({attributeName, text.substr(i, end - i)});
            i = end + 1;
        }
        elements.push_back(std::move(element));
        if (!selfClosing)
            open.push_back(elements.size() - 1);
    }
    return elements;
}

// ---- shapes ----

Subpath polygonOf(std::initializer_list<Point> points)
{
    return {std::vector<Point>(points), true};
}

Subpath ellipseOf(double cx, double cy, double rx, double ry)
{
    Subpath path;
    path.closed = true;
    for (int step = 0; step < RoundSteps; ++step) {
        const double angle = 2.0 * Pi * step / RoundSteps;
        path.points.push_back({cx + rx * std::cos(angle), cy + ry * std::sin(angle)});
    }
    return path;
}

std::vector<Subpath> pointsOf(std::string_view text, bool closed)
{
    Subpath path;
    path.closed = closed;
    std::size_t i = 0;
    std::vector<double> values;
    while (i < text.size()) {
        if (isSpace(text[i]) || text[i] == ',') {
            ++i;
            continue;
        }
        double value = 0.0;
        if (!svg::scanNumber(text, i, value))
            break;
        values.push_back(value);
    }
    for (std::size_t k = 0; k + 1 < values.size(); k += 2)
        path.points.push_back({values[k], values[k + 1]});
    return {path};
}

// The path data of a checked path: lines, and curves cut into short straight pieces. Arcs do not exist (the check refuses them).
class PathReader
{
public:
    explicit PathReader(std::string_view text) : m_text(text) {}

    std::vector<Subpath> read()
    {
        while (true) {
            skip();
            if (m_i >= m_text.size())
                break;
            if (isLetter(m_text[m_i])) {
                m_command = m_text[m_i++];
                if (upper(m_command) == 'Z') {
                    closePath();
                    continue;
                }
            } else if (m_command == 'M') {
                m_command = 'L'; // more pairs after a move are lines
            } else if (m_command == 'm') {
                m_command = 'l';
            }
            if (!step())
                break;
        }
        flush();
        return std::move(m_paths);
    }

private:
    static char upper(char c) { return static_cast<char>(c & ~0x20); }

    void skip()
    {
        while (m_i < m_text.size() && (isSpace(m_text[m_i]) || m_text[m_i] == ','))
            ++m_i;
    }

    bool next(double &value)
    {
        skip();
        return svg::scanNumber(m_text, m_i, value);
    }

    bool pair(Point &p, bool relative)
    {
        double x = 0.0;
        double y = 0.0;
        if (!next(x) || !next(y))
            return false;
        p = relative ? Point{m_current.x + x, m_current.y + y} : Point{x, y};
        return true;
    }

    void flush()
    {
        if (m_path.points.size() > 1)
            m_paths.push_back(std::move(m_path));
        m_path = {};
    }

    void closePath()
    {
        m_path.closed = true;
        flush();
        m_current = m_start;
        m_path.points.push_back(m_current);
    }

    void lineTo(Point p)
    {
        m_path.points.push_back(p);
        m_current = p;
    }

    void cubic(Point c1, Point c2, Point end)
    {
        const Point from = m_current;
        for (int k = 1; k <= CurveSteps; ++k) {
            const double t = static_cast<double>(k) / CurveSteps;
            const double u = 1.0 - t;
            lineTo({u * u * u * from.x + 3 * u * u * t * c1.x + 3 * u * t * t * c2.x + t * t * t * end.x,
                    u * u * u * from.y + 3 * u * u * t * c1.y + 3 * u * t * t * c2.y + t * t * t * end.y});
        }
        m_lastControl = c2;
        m_lastWasCubic = true;
    }

    void quadratic(Point c, Point end)
    {
        const Point from = m_current;
        for (int k = 1; k <= CurveSteps; ++k) {
            const double t = static_cast<double>(k) / CurveSteps;
            const double u = 1.0 - t;
            lineTo({u * u * from.x + 2 * u * t * c.x + t * t * end.x, u * u * from.y + 2 * u * t * c.y + t * t * end.y});
        }
        m_lastControl = c;
        m_lastWasQuadratic = true;
    }

    bool step()
    {
        const bool relative = m_command >= 'a';
        const bool wasCubic = m_lastWasCubic;
        const bool wasQuadratic = m_lastWasQuadratic;
        m_lastWasCubic = false;
        m_lastWasQuadratic = false;
        Point a;
        Point b;
        Point c;
        double v = 0.0;
        switch (upper(m_command)) {
        case 'M':
            if (!pair(a, relative))
                return false;
            flush();
            m_current = a;
            m_start = a;
            m_path.points.push_back(a);
            return true;
        case 'L':
            if (!pair(a, relative))
                return false;
            lineTo(a);
            return true;
        case 'H':
            if (!next(v))
                return false;
            lineTo({relative ? m_current.x + v : v, m_current.y});
            return true;
        case 'V':
            if (!next(v))
                return false;
            lineTo({m_current.x, relative ? m_current.y + v : v});
            return true;
        case 'C':
            if (!pair(a, relative) || !pair(b, relative) || !pair(c, relative))
                return false;
            cubic(a, b, c);
            return true;
        case 'S': {
            if (!pair(b, relative) || !pair(c, relative))
                return false;
            const Point first = wasCubic ? Point{2 * m_current.x - m_lastControl.x, 2 * m_current.y - m_lastControl.y} : m_current;
            cubic(first, b, c);
            return true;
        }
        case 'Q':
            if (!pair(a, relative) || !pair(b, relative))
                return false;
            quadratic(a, b);
            return true;
        case 'T': {
            if (!pair(b, relative))
                return false;
            const Point control = wasQuadratic ? Point{2 * m_current.x - m_lastControl.x, 2 * m_current.y - m_lastControl.y} : m_current;
            quadratic(control, b);
            return true;
        }
        default:
            return false;
        }
    }

    std::string_view m_text;
    std::size_t m_i = 0;
    char m_command = 0;
    Point m_current;
    Point m_start;
    Point m_lastControl;
    bool m_lastWasCubic = false;
    bool m_lastWasQuadratic = false;
    Subpath m_path;
    std::vector<Subpath> m_paths;
};

void measure(Shape &shape)
{
    bool first = true;
    for (const Subpath &path : shape.subpaths) {
        for (const Point &p : path.points) {
            if (first) {
                shape.low = shape.high = p;
                first = false;
            }
            shape.low = {std::min(shape.low.x, p.x), std::min(shape.low.y, p.y)};
            shape.high = {std::max(shape.high.x, p.x), std::max(shape.high.y, p.y)};
        }
    }
}

std::vector<Subpath> geometryOf(const RawElement &element)
{
    const std::string_view name = element.name;
    if (name == "rect") {
        const double x = number(element, "x", 0.0);
        const double y = number(element, "y", 0.0);
        const double w = number(element, "width", 0.0);
        const double h = number(element, "height", 0.0);
        if (!(w > 0.0) || !(h > 0.0))
            return {};
        return {polygonOf({{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}})};
    }
    if (name == "circle") {
        const double r = number(element, "r", 0.0);
        return r > 0.0 ? std::vector<Subpath>{ellipseOf(number(element, "cx", 0.0), number(element, "cy", 0.0), r, r)} : std::vector<Subpath>{};
    }
    if (name == "ellipse") {
        const double rx = number(element, "rx", 0.0);
        const double ry = number(element, "ry", 0.0);
        return rx > 0.0 && ry > 0.0 ? std::vector<Subpath>{ellipseOf(number(element, "cx", 0.0), number(element, "cy", 0.0), rx, ry)} : std::vector<Subpath>{};
    }
    if (name == "line")
        return {{{{number(element, "x1", 0.0), number(element, "y1", 0.0)}, {number(element, "x2", 0.0), number(element, "y2", 0.0)}}, false}};
    if (name == "polyline")
        return pointsOf(find(element, "points"), false);
    if (name == "polygon")
        return pointsOf(find(element, "points"), true);
    if (name == "path")
        return PathReader(find(element, "d")).read();
    return {};
}

bool isShapeName(std::string_view name)
{
    return name == "rect" || name == "circle" || name == "ellipse" || name == "line" || name == "polyline" || name == "polygon" || name == "path";
}

// ---- reading the style ----

// A fill or stroke value: none, a colour, or url(#id) (the id is kept and found once every gradient is known).
void readPaint(std::string_view value, Paint &paint, std::string &url)
{
    url.clear();
    if (value == "none") {
        paint = Paint{};
    } else if (value.starts_with("url(#")) {
        paint = Paint{Paint::Kind::Gradient, {}, 0};
        url = std::string(value.substr(5, value.size() - 6));
    } else if (const auto colour = hexColour(value)) {
        paint = Paint{Paint::Kind::Solid, *colour, 0};
    }
}

Style styleOf(const RawElement &element, const Style &parent)
{
    Style style = parent;
    if (has(element, "fill"))
        readPaint(find(element, "fill"), style.fill, style.fillUrl);
    if (has(element, "stroke"))
        readPaint(find(element, "stroke"), style.stroke, style.strokeUrl);
    style.strokeWidth = number(element, "stroke-width", parent.strokeWidth);
    style.fillOpacity = std::clamp(number(element, "fill-opacity", parent.fillOpacity), 0.0, 1.0);
    style.strokeOpacity = std::clamp(number(element, "stroke-opacity", parent.strokeOpacity), 0.0, 1.0);
    style.opacity = parent.opacity * std::clamp(number(element, "opacity", 1.0), 0.0, 1.0);
    if (has(element, "fill-rule"))
        style.evenOdd = find(element, "fill-rule") == "evenodd";
    if (has(element, "transform"))
        style.ctm = parent.ctm.after(parseTransform(find(element, "transform")));
    return style;
}

std::size_t gradientIndex(const std::vector<Gradient> &gradients, const std::string &id)
{
    for (std::size_t i = 0; i < gradients.size(); ++i) {
        if (gradients[i].id == id)
            return i;
    }
    return gradients.size();
}

Gradient gradientOf(const RawElement &element, const std::vector<RawElement> &all, std::size_t self)
{
    Gradient gradient;
    gradient.id = std::string(find(element, "id"));
    gradient.radial = element.name == "radialGradient";
    gradient.userSpace = find(element, "gradientUnits") == "userSpaceOnUse";
    const std::string_view spread = find(element, "spreadMethod");
    if (spread == "reflect")
        gradient.spread = Spread::Reflect;
    else if (spread == "repeat")
        gradient.spread = Spread::Repeat;
    if (has(element, "gradientTransform"))
        gradient.transform = parseTransform(find(element, "gradientTransform"));
    if (gradient.radial)
        gradient.coords = {length(element, "cx", {50, true}), length(element, "cy", {50, true}), length(element, "r", {50, true}), Length{}};
    else
        gradient.coords = {length(element, "x1", {0, true}), length(element, "y1", {0, true}), length(element, "x2", {100, true}), length(element, "y2", {0, true})};
    double previous = 0.0;
    for (const RawElement &child : all) {
        if (child.parent != self || child.name != "stop")
            continue;
        Stop stop;
        const Length offset = length(child, "offset", {0, false});
        stop.offset = std::clamp(offset.percent ? offset.value / 100.0 : offset.value, previous, 1.0);
        previous = stop.offset;
        stop.colour = hexColour(find(child, "stop-color")).value_or(Colour{});
        stop.opacity = std::clamp(number(child, "stop-opacity", 1.0), 0.0, 1.0);
        gradient.stops.push_back(stop);
    }
    return gradient;
}

// ---- the colour of one point ----

bool crossesInside(const Shape &shape, Point q)
{
    int winding = 0;
    int crossings = 0;
    for (const Subpath &path : shape.subpaths) {
        const std::size_t n = path.points.size();
        for (std::size_t k = 0; k < n; ++k) {
            const Point a = path.points[k];
            const Point b = path.points[(k + 1) % n];
            if ((a.y > q.y) != (b.y > q.y)) {
                const double at = a.x + (q.y - a.y) * (b.x - a.x) / (b.y - a.y);
                if (q.x < at) {
                    ++crossings;
                    winding += b.y > a.y ? 1 : -1;
                }
            }
        }
    }
    return shape.evenOdd ? (crossings % 2) != 0 : winding != 0;
}

double distanceToSegment(Point p, Point a, Point b)
{
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double lengthSquared = dx * dx + dy * dy;
    double t = lengthSquared > 0.0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / lengthSquared : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

bool onStroke(const Shape &shape, Point q)
{
    const double half = shape.strokeWidth / 2.0;
    for (const Subpath &path : shape.subpaths) {
        const std::size_t n = path.points.size();
        const std::size_t pieces = path.closed ? n : n - 1;
        for (std::size_t k = 0; k < pieces; ++k) {
            if (distanceToSegment(q, path.points[k], path.points[(k + 1) % n]) <= half)
                return true;
        }
    }
    return false;
}

double spreadOf(double t, Spread spread)
{
    switch (spread) {
    case Spread::Pad:
        return std::clamp(t, 0.0, 1.0);
    case Spread::Repeat:
        return t - std::floor(t);
    case Spread::Reflect: {
        double u = std::fmod(t, 2.0);
        if (u < 0.0)
            u += 2.0;
        return u > 1.0 ? 2.0 - u : u;
    }
    }
    return 0.0;
}

SvgPixel stopsAt(const Gradient &gradient, double t)
{
    if (gradient.stops.empty())
        return {};
    const Stop *low = &gradient.stops.front();
    if (t <= low->offset)
        return {low->colour.red, low->colour.green, low->colour.blue, low->opacity};
    for (std::size_t k = 1; k < gradient.stops.size(); ++k) {
        const Stop &high = gradient.stops[k];
        if (t <= high.offset) {
            const double span = high.offset - low->offset;
            const double share = span > 0.0 ? (t - low->offset) / span : 1.0;
            return {low->colour.red + (high.colour.red - low->colour.red) * share, low->colour.green + (high.colour.green - low->colour.green) * share,
                    low->colour.blue + (high.colour.blue - low->colour.blue) * share, low->opacity + (high.opacity - low->opacity) * share};
        }
        low = &high;
    }
    return {low->colour.red, low->colour.green, low->colour.blue, low->opacity};
}

} // namespace

struct SvgImage::Data
{
    Point origin;
    Point size;
    std::vector<Gradient> gradients;
    std::vector<Shape> shapes;

    [[nodiscard]] double resolve(const Gradient &gradient, const Length &value, int axis) const
    {
        if (!gradient.userSpace)
            return value.percent ? value.value / 100.0 : value.value;
        if (!value.percent)
            return value.value;
        double reference = std::sqrt((size.x * size.x + size.y * size.y) / 2.0); // a radius: the normalised diagonal
        if (axis == 0)
            reference = size.x;
        else if (axis == 1)
            reference = size.y;
        return value.value / 100.0 * reference;
    }

    // The colour a gradient gives at `q`, a point in the coordinates of the shape.
    [[nodiscard]] SvgPixel gradientAt(const Gradient &gradient, const Shape &shape, Point q) const
    {
        Point p = q;
        if (!gradient.userSpace) {
            const double w = shape.high.x - shape.low.x;
            const double h = shape.high.y - shape.low.y;
            if (!(w > 0.0) || !(h > 0.0))
                return {};
            p = {(q.x - shape.low.x) / w, (q.y - shape.low.y) / h};
        }
        const auto back = gradient.transform.inverse();
        if (!back)
            return {};
        p = back->apply(p);
        double t = 0.0;
        if (gradient.radial) {
            const double cx = resolve(gradient, gradient.coords[0], 0);
            const double cy = resolve(gradient, gradient.coords[1], 1);
            const double r = resolve(gradient, gradient.coords[2], 2);
            t = r > 0.0 ? std::hypot(p.x - cx, p.y - cy) / r : 1.0;
        } else {
            const double x1 = resolve(gradient, gradient.coords[0], 0);
            const double y1 = resolve(gradient, gradient.coords[1], 1);
            const double x2 = resolve(gradient, gradient.coords[2], 0);
            const double y2 = resolve(gradient, gradient.coords[3], 1);
            const double dx = x2 - x1;
            const double dy = y2 - y1;
            const double lengthSquared = dx * dx + dy * dy;
            t = lengthSquared > 0.0 ? ((p.x - x1) * dx + (p.y - y1) * dy) / lengthSquared : 1.0;
        }
        return stopsAt(gradient, spreadOf(t, gradient.spread));
    }

    [[nodiscard]] SvgPixel paintAt(const Paint &paint, const Shape &shape, Point q) const
    {
        if (paint.kind == Paint::Kind::Solid)
            return {paint.colour.red, paint.colour.green, paint.colour.blue, 1.0};
        if (paint.kind == Paint::Kind::Gradient && paint.gradient < gradients.size())
            return gradientAt(gradients[paint.gradient], shape, q);
        return {};
    }
};

namespace {

// `source` over `below` (neither multiplied by its alpha).
void over(SvgPixel &below, const SvgPixel &source, double opacity)
{
    const double sa = std::clamp(source.alpha * opacity, 0.0, 1.0);
    if (!(sa > 0.0))
        return;
    const double outAlpha = sa + below.alpha * (1.0 - sa);
    below.red = (source.red * sa + below.red * below.alpha * (1.0 - sa)) / outAlpha;
    below.green = (source.green * sa + below.green * below.alpha * (1.0 - sa)) / outAlpha;
    below.blue = (source.blue * sa + below.blue * below.alpha * (1.0 - sa)) / outAlpha;
    below.alpha = outAlpha;
}

} // namespace

SvgImage::SvgImage(std::shared_ptr<const Data> data) : m_data(std::move(data)) {}

std::size_t SvgImage::shapeCount() const
{
    return m_data->shapes.size();
}

std::optional<SvgImage> SvgImage::parse(std::string_view svg)
{
    if (!checkSvgTexture(svg).ok())
        return std::nullopt;
    const auto elements = readElements(svg);
    if (!elements || elements->empty())
        return std::nullopt;
    auto data = std::make_shared<Data>();
    // the viewBox is required and was checked
    {
        const std::string_view box = find(elements->front(), "viewBox");
        std::array<double, 4> v{};
        std::size_t i = 0;
        for (double &value : v) {
            while (i < box.size() && (isSpace(box[i]) || box[i] == ','))
                ++i;
            if (!svg::scanNumber(box, i, value))
                return std::nullopt;
        }
        data->origin = {v[0], v[1]};
        data->size = {v[2], v[3]};
    }
    for (std::size_t k = 0; k < elements->size(); ++k) {
        const RawElement &element = (*elements)[k];
        if (element.name == "linearGradient" || element.name == "radialGradient")
            data->gradients.push_back(gradientOf(element, *elements, k));
    }
    std::vector<Style> styles(elements->size());
    for (std::size_t k = 0; k < elements->size(); ++k) {
        const RawElement &element = (*elements)[k];
        const Style parent = element.parent == NoParent ? Style{} : styles[element.parent];
        styles[k] = styleOf(element, parent);
        if (!isShapeName(element.name))
            continue;
        const auto inverse = styles[k].ctm.inverse();
        if (!inverse)
            continue;
        Shape shape;
        shape.subpaths = geometryOf(element);
        if (shape.subpaths.empty())
            continue;
        shape.inverse = *inverse;
        shape.fill = styles[k].fill;
        shape.stroke = styles[k].stroke;
        if (shape.fill.kind == Paint::Kind::Gradient)
            shape.fill.gradient = gradientIndex(data->gradients, styles[k].fillUrl);
        if (shape.stroke.kind == Paint::Kind::Gradient)
            shape.stroke.gradient = gradientIndex(data->gradients, styles[k].strokeUrl);
        shape.strokeWidth = styles[k].strokeWidth;
        shape.fillOpacity = styles[k].fillOpacity;
        shape.strokeOpacity = styles[k].strokeOpacity;
        shape.opacity = styles[k].opacity;
        shape.evenOdd = styles[k].evenOdd;
        measure(shape);
        data->shapes.push_back(std::move(shape));
    }
    return SvgImage(std::move(data));
}

SvgPixel SvgImage::sample(double u, double v) const
{
    if (!std::isfinite(u) || !std::isfinite(v))
        return {};
    // The right and bottom edges of a shape are not inside it: the last point of the picture is taken just before the edge, so that a LED at the very end shows what is at the end.
    constexpr double Edge = 1.0 - 1.0e-9;
    const Point picture{m_data->origin.x + std::clamp(u, 0.0, Edge) * m_data->size.x, m_data->origin.y + std::clamp(v, 0.0, Edge) * m_data->size.y};
    SvgPixel result;
    for (const Shape &shape : m_data->shapes) {
        const Point q = shape.inverse.apply(picture);
        if (shape.fill.kind != Paint::Kind::None && crossesInside(shape, q))
            over(result, m_data->paintAt(shape.fill, shape, q), shape.fillOpacity * shape.opacity);
        if (shape.stroke.kind != Paint::Kind::None && shape.strokeWidth > 0.0 && onStroke(shape, q))
            over(result, m_data->paintAt(shape.stroke, shape, q), shape.strokeOpacity * shape.opacity);
    }
    return result;
}

} // namespace galleon::keyboard
