// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "galleon/keyboard/SvgTexture.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <string>
#include <system_error>
#include <vector>

namespace galleon::keyboard {
namespace {

using Error = SvgTextureError;

constexpr double MaxMagnitude = 1.0e6;
constexpr std::size_t MaxNumberChars = 24;
constexpr std::size_t MaxAttributesPerElement = 16;
constexpr std::size_t MaxTransformChars = 256;
constexpr std::size_t MaxTransformFunctions = 8;
constexpr std::size_t MaxIdChars = 32;
constexpr double MaxStrokeWidth = 1000.0;

enum class El : std::uint8_t { Svg, G, Defs, Linear, Radial, Stop, Rect, Circle, Ellipse, Line, Polyline, Polygon, Path };

enum class Kind : std::uint8_t {
    Id,
    Num,
    NonNeg,
    Len,
    Unit,
    Offset,
    StrokeWidth,
    Paint,
    StopColour,
    Transform,
    Points,
    PathData,
    FillRule,
    LineCap,
    LineJoin,
    GradUnits,
    Spread,
    ViewBox,
    Aspect,
    Xmlns,
    Version
};

struct AttrDef
{
    std::string_view name;
    Kind kind;
};

struct ElementDef
{
    std::string_view name;
    El element;
};

constexpr std::array<ElementDef, 13> Elements{{{"svg", El::Svg},
                                               {"g", El::G},
                                               {"defs", El::Defs},
                                               {"linearGradient", El::Linear},
                                               {"radialGradient", El::Radial},
                                               {"stop", El::Stop},
                                               {"rect", El::Rect},
                                               {"circle", El::Circle},
                                               {"ellipse", El::Ellipse},
                                               {"line", El::Line},
                                               {"polyline", El::Polyline},
                                               {"polygon", El::Polygon},
                                               {"path", El::Path}}};

constexpr std::array<AttrDef, 11> Presentation{{{"id", Kind::Id},
                                                {"fill", Kind::Paint},
                                                {"stroke", Kind::Paint},
                                                {"stroke-width", Kind::StrokeWidth},
                                                {"opacity", Kind::Unit},
                                                {"fill-opacity", Kind::Unit},
                                                {"stroke-opacity", Kind::Unit},
                                                {"fill-rule", Kind::FillRule},
                                                {"stroke-linecap", Kind::LineCap},
                                                {"stroke-linejoin", Kind::LineJoin},
                                                {"transform", Kind::Transform}}};

constexpr std::array<AttrDef, 6> SvgAttrs{{{"viewBox", Kind::ViewBox},
                                           {"width", Kind::NonNeg},
                                           {"height", Kind::NonNeg},
                                           {"xmlns", Kind::Xmlns},
                                           {"version", Kind::Version},
                                           {"preserveAspectRatio", Kind::Aspect}}};
constexpr std::array<AttrDef, 1> IdOnly{{{"id", Kind::Id}}};
constexpr std::array<AttrDef, 8> LinearAttrs{{{"id", Kind::Id},
                                              {"x1", Kind::Len},
                                              {"y1", Kind::Len},
                                              {"x2", Kind::Len},
                                              {"y2", Kind::Len},
                                              {"gradientUnits", Kind::GradUnits},
                                              {"gradientTransform", Kind::Transform},
                                              {"spreadMethod", Kind::Spread}}};
constexpr std::array<AttrDef, 9> RadialAttrs{{{"id", Kind::Id},
                                              {"cx", Kind::Len},
                                              {"cy", Kind::Len},
                                              {"r", Kind::Len},
                                              {"fx", Kind::Len},
                                              {"fy", Kind::Len},
                                              {"gradientUnits", Kind::GradUnits},
                                              {"gradientTransform", Kind::Transform},
                                              {"spreadMethod", Kind::Spread}}};
constexpr std::array<AttrDef, 3> StopAttrs{{{"offset", Kind::Offset}, {"stop-color", Kind::StopColour}, {"stop-opacity", Kind::Unit}}};
constexpr std::array<AttrDef, 6> RectAttrs{{{"x", Kind::Num}, {"y", Kind::Num}, {"width", Kind::NonNeg}, {"height", Kind::NonNeg}, {"rx", Kind::NonNeg}, {"ry", Kind::NonNeg}}};
constexpr std::array<AttrDef, 3> CircleAttrs{{{"cx", Kind::Num}, {"cy", Kind::Num}, {"r", Kind::NonNeg}}};
constexpr std::array<AttrDef, 4> EllipseAttrs{{{"cx", Kind::Num}, {"cy", Kind::Num}, {"rx", Kind::NonNeg}, {"ry", Kind::NonNeg}}};
constexpr std::array<AttrDef, 4> LineAttrs{{{"x1", Kind::Num}, {"y1", Kind::Num}, {"x2", Kind::Num}, {"y2", Kind::Num}}};
constexpr std::array<AttrDef, 1> PointsAttrs{{{"points", Kind::Points}}};
constexpr std::array<AttrDef, 1> PathAttrs{{{"d", Kind::PathData}}};

bool isShape(El element)
{
    switch (element) {
    case El::Rect:
    case El::Circle:
    case El::Ellipse:
    case El::Line:
    case El::Polyline:
    case El::Polygon:
    case El::Path:
        return true;
    case El::Svg:
    case El::G:
    case El::Defs:
    case El::Linear:
    case El::Radial:
    case El::Stop:
        return false;
    }
    return false;
}

bool isGradient(El element)
{
    return element == El::Linear || element == El::Radial;
}

// What an element may contain: the children are on a closed list too.
bool mayContain(El parent, El child)
{
    switch (parent) {
    case El::Svg:
        return child == El::G || child == El::Defs || isShape(child);
    case El::G:
        return child == El::G || isShape(child);
    case El::Defs:
        return isGradient(child);
    case El::Linear:
    case El::Radial:
        return child == El::Stop;
    default:
        return false;
    }
}

template <std::size_t N>
const AttrDef *findIn(const std::array<AttrDef, N> &list, std::string_view name)
{
    for (const AttrDef &def : list) {
        if (def.name == name)
            return &def;
    }
    return nullptr;
}

const AttrDef *ownAttribute(El element, std::string_view name)
{
    switch (element) {
    case El::Svg:
        return findIn(SvgAttrs, name);
    case El::G:
        return nullptr;
    case El::Defs:
        return findIn(IdOnly, name);
    case El::Linear:
        return findIn(LinearAttrs, name);
    case El::Radial:
        return findIn(RadialAttrs, name);
    case El::Stop:
        return findIn(StopAttrs, name);
    case El::Rect:
        return findIn(RectAttrs, name);
    case El::Circle:
        return findIn(CircleAttrs, name);
    case El::Ellipse:
        return findIn(EllipseAttrs, name);
    case El::Line:
        return findIn(LineAttrs, name);
    case El::Polyline:
    case El::Polygon:
        return findIn(PointsAttrs, name);
    case El::Path:
        return findIn(PathAttrs, name);
    }
    return nullptr;
}

const AttrDef *findAttribute(El element, std::string_view name)
{
    if (const AttrDef *own = ownAttribute(element, name))
        return own;
    if (element == El::G || isShape(element))
        return findIn(Presentation, name);
    return nullptr;
}

bool isSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

bool isAlpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isHex(char c)
{
    return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool startsWith(std::string_view text, std::string_view prefix)
{
    return text.substr(0, prefix.size()) == prefix;
}

bool validId(std::string_view id)
{
    if (id.empty() || id.size() > MaxIdChars || !isAlpha(id.front()))
        return false;
    return std::ranges::all_of(id, [](char c) { return isAlpha(c) || isDigit(c) || c == '_' || c == '-'; });
}

bool validHexColour(std::string_view value)
{
    if (value.size() != 4 && value.size() != 7)
        return false;
    if (value.front() != '#')
        return false;
    return std::ranges::all_of(value.substr(1), isHex);
}

// The checker keeps the counters and the ids of the whole texture.
class Checker
{
public:
    Error check(std::string_view svg);

private:
    struct Reference
    {
        std::string_view id;
    };
    struct Identity
    {
        std::string_view id;
        bool gradient;
    };
    struct Tag
    {
        std::string_view name;
        El element;
        bool closing;
        bool selfClosing;
    };

    // The scanner of the document.
    Error parseDocument();
    Error parseTag(Tag &tag);
    Error parseName(std::string_view &name);
    Error parseAttributes(El element, bool &selfClosing);
    Error parseAttribute(El element, std::vector<std::string_view> &seen);
    Error openElement(El element);
    Error closeElement(std::string_view name);
    [[nodiscard]] Error finish() const;

    // The grammars of the values.
    Error checkValue(El element, const AttrDef &def, std::string_view value);
    Error checkPaint(std::string_view value, bool allowNone);
    Error recordId(El element, std::string_view value);
    bool readNumber(std::string_view s, std::size_t &i, double &out);
    bool wholeNumber(std::string_view s, double minimum, double maximum, bool percent);
    bool wholeNumberList(std::string_view s, std::size_t minimum, bool evenCount);
    bool viewBox(std::string_view s);
    bool transformList(std::string_view s);
    bool transformFunction(std::string_view s, std::size_t &i);
    bool pathData(std::string_view s);
    bool pathNumber(std::string_view s, std::size_t &i);
    static bool oneOf(std::string_view value, std::initializer_list<std::string_view> words);

    void skipSpace() { while (pos_ < text_.size() && isSpace(text_[pos_])) ++pos_; }

    std::string_view text_;
    std::size_t pos_ = 0;
    std::size_t elements_ = 0;
    std::size_t numbers_ = 0;
    bool numbersOverflow_ = false;
    bool rootSeen_ = false;
    bool rootClosed_ = false;
    bool rootHasViewBox_ = false;
    std::vector<El> open_;
    std::vector<std::string_view> openNames_;
    std::vector<Identity> identities_;
    std::vector<Reference> references_;
};

bool Checker::oneOf(std::string_view value, std::initializer_list<std::string_view> words)
{
    return std::ranges::any_of(words, [&](std::string_view word) { return value == word; });
}

// [+-]? (digits ('.' digits*)? | '.' digits+) ([eE] [+-]? digits+)? : read with this grammar BEFORE any conversion, because std::from_chars accepts "inf", "nan"
// and hexadecimal forms that the SVG grammar does not.
bool Checker::readNumber(std::string_view s, std::size_t &i, double &out)
{
    const std::size_t start = i;
    std::size_t j = i;
    if (j < s.size() && (s[j] == '+' || s[j] == '-'))
        ++j;
    std::size_t digits = 0;
    while (j < s.size() && isDigit(s[j])) {
        ++j;
        ++digits;
    }
    if (j < s.size() && s[j] == '.') {
        ++j;
        while (j < s.size() && isDigit(s[j])) {
            ++j;
            ++digits;
        }
    }
    if (digits == 0)
        return false;
    if (j < s.size() && (s[j] == 'e' || s[j] == 'E')) {
        std::size_t k = j + 1;
        if (k < s.size() && (s[k] == '+' || s[k] == '-'))
            ++k;
        std::size_t exponent = 0;
        while (k < s.size() && isDigit(s[k])) {
            ++k;
            ++exponent;
        }
        if (exponent > 0)
            j = k;
    }
    if (j - start > MaxNumberChars)
        return false;
    if (++numbers_ > MaxSvgNumbers) {
        numbersOverflow_ = true;
        return false;
    }
    std::size_t from = start;
    if (s[from] == '+')
        ++from;
    double value = 0.0;
    const auto result = std::from_chars(s.data() + from, s.data() + j, value);
    if (result.ec != std::errc{} || result.ptr != s.data() + j)
        return false;
    if (!std::isfinite(value) || std::fabs(value) > MaxMagnitude)
        return false;
    out = value;
    i = j;
    return true;
}

// The whole value is one number (with `%` when `percent`), inside [minimum, maximum] (percent: the same bounds, in percent).
bool Checker::wholeNumber(std::string_view s, double minimum, double maximum, bool percent)
{
    std::size_t i = 0;
    double value = 0.0;
    if (!readNumber(s, i, value))
        return false;
    if (i < s.size() && s[i] == '%' && percent)
        ++i;
    return i == s.size() && value >= minimum && value <= maximum;
}

// Numbers separated by spaces and single commas, nothing else.
bool Checker::wholeNumberList(std::string_view s, std::size_t minimum, bool evenCount)
{
    std::size_t i = 0;
    std::size_t count = 0;
    while (true) {
        while (i < s.size() && isSpace(s[i]))
            ++i;
        if (i == s.size())
            break;
        double value = 0.0;
        if (!readNumber(s, i, value))
            return false;
        ++count;
        while (i < s.size() && isSpace(s[i]))
            ++i;
        if (i < s.size() && s[i] == ',') {
            ++i;
            while (i < s.size() && isSpace(s[i]))
                ++i;
            if (i == s.size())
                return false; // a trailing comma
        }
    }
    return count >= minimum && (!evenCount || count % 2 == 0);
}

bool Checker::viewBox(std::string_view s)
{
    std::size_t i = 0;
    std::array<double, 4> values{};
    for (std::size_t n = 0; n < values.size(); ++n) {
        while (i < s.size() && (isSpace(s[i]) || (n > 0 && s[i] == ',')))
            ++i;
        if (!readNumber(s, i, values.at(n)))
            return false;
    }
    while (i < s.size() && isSpace(s[i]))
        ++i;
    return i == s.size() && values.at(2) > 0.0 && values.at(3) > 0.0;
}

bool Checker::transformFunction(std::string_view s, std::size_t &i)
{
    const std::size_t nameStart = i;
    while (i < s.size() && isAlpha(s[i]))
        ++i;
    const std::string_view name = s.substr(nameStart, i - nameStart);
    while (i < s.size() && isSpace(s[i]))
        ++i;
    if (i >= s.size() || s[i] != '(')
        return false;
    ++i;
    std::size_t count = 0;
    while (true) {
        while (i < s.size() && (isSpace(s[i]) || (count > 0 && s[i] == ',')))
            ++i;
        if (i < s.size() && s[i] == ')') {
            ++i;
            break;
        }
        double value = 0.0;
        if (!readNumber(s, i, value))
            return false;
        ++count;
    }
    if (name == "matrix")
        return count == 6;
    if (name == "translate" || name == "scale")
        return count == 1 || count == 2;
    if (name == "rotate")
        return count == 1 || count == 3;
    if (name == "skewX" || name == "skewY")
        return count == 1;
    return false;
}

bool Checker::transformList(std::string_view s)
{
    if (s.size() > MaxTransformChars)
        return false;
    std::size_t i = 0;
    std::size_t functions = 0;
    while (true) {
        while (i < s.size() && (isSpace(s[i]) || (functions > 0 && s[i] == ',')))
            ++i;
        if (i == s.size())
            break;
        if (++functions > MaxTransformFunctions || !transformFunction(s, i))
            return false;
    }
    return functions > 0;
}

// Path data without arcs (A, a): the command letter, then groups of numbers of the arity of that command (an extra group repeats the command).
bool Checker::pathNumber(std::string_view s, std::size_t &i)
{
    double value = 0.0;
    if (!readNumber(s, i, value))
        return false;
    while (i < s.size() && isSpace(s[i]))
        ++i;
    if (i < s.size() && s[i] == ',') {
        ++i;
        while (i < s.size() && isSpace(s[i]))
            ++i;
        // A comma is followed by a number, never by a command or the end.
        return i < s.size() && (isDigit(s[i]) || s[i] == '.' || s[i] == '+' || s[i] == '-');
    }
    return true;
}

bool Checker::pathData(std::string_view s)
{
    std::size_t i = 0;
    char command = 0;
    std::size_t arity = 0;
    std::size_t need = 0;
    std::size_t groups = 0;
    const auto complete = [&] { return command != 0 && need == arity && (arity == 0 || groups > 0); };
    while (true) {
        while (i < s.size() && isSpace(s[i]))
            ++i;
        if (i == s.size())
            break;
        const char c = s[i];
        if (isAlpha(c)) {
            const char upper = static_cast<char>(c & ~0x20);
            std::size_t wanted = 0;
            switch (upper) {
            case 'M':
            case 'L':
            case 'T':
                wanted = 2;
                break;
            case 'H':
            case 'V':
                wanted = 1;
                break;
            case 'C':
                wanted = 6;
                break;
            case 'S':
            case 'Q':
                wanted = 4;
                break;
            case 'Z':
                wanted = 0;
                break;
            default:
                return false; // arcs (A) and anything unknown
            }
            if (command == 0 && upper != 'M')
                return false;
            if (command != 0 && !complete())
                return false;
            command = c;
            arity = wanted;
            need = wanted;
            groups = 0;
            ++i;
        } else {
            if (command == 0 || arity == 0)
                return false;
            if (!pathNumber(s, i))
                return false;
            if (--need == 0) {
                ++groups;
                need = arity;
            }
        }
    }
    return complete();
}

Error Checker::checkPaint(std::string_view value, bool allowNone)
{
    if (allowNone && value == "none")
        return Error::Ok;
    if (validHexColour(value))
        return Error::Ok;
    if (startsWith(value, "url(") || value.find("url") != std::string_view::npos) {
        // Only url(#id), and the id must be a gradient of this texture (checked at the end, once every id is known).
        constexpr std::string_view open = "url(#";
        if (allowNone && startsWith(value, open) && value.back() == ')') {
            const std::string_view id = value.substr(open.size(), value.size() - open.size() - 1);
            if (validId(id)) {
                references_.push_back({id});
                return Error::Ok;
            }
        }
        return Error::ExternalReference;
    }
    return Error::BadValue;
}

Error Checker::recordId(El element, std::string_view value)
{
    if (!validId(value))
        return Error::BadValue;
    for (const Identity &known : identities_) {
        if (known.id == value)
            return Error::UnknownReference; // an id used twice
    }
    identities_.push_back({value, isGradient(element)});
    return Error::Ok;
}

Error Checker::checkValue(El element, const AttrDef &def, std::string_view value)
{
    bool good = false;
    switch (def.kind) {
    case Kind::Id:
        return recordId(element, value);
    case Kind::Paint:
        return checkPaint(value, true);
    case Kind::StopColour:
        return checkPaint(value, false);
    case Kind::Num:
        good = wholeNumber(value, -MaxMagnitude, MaxMagnitude, false);
        break;
    case Kind::NonNeg:
        good = wholeNumber(value, 0.0, MaxMagnitude, false);
        break;
    case Kind::Len:
        good = wholeNumber(value, -MaxMagnitude, MaxMagnitude, true);
        break;
    case Kind::Unit:
        good = wholeNumber(value, 0.0, 1.0, false);
        break;
    case Kind::Offset:
        good = wholeNumber(value, 0.0, 100.0, true) && (value.back() == '%' || wholeNumber(value, 0.0, 1.0, false));
        break;
    case Kind::StrokeWidth:
        good = wholeNumber(value, 0.0, MaxStrokeWidth, false);
        break;
    case Kind::Transform:
        good = transformList(value);
        break;
    case Kind::Points:
        good = wholeNumberList(value, 2, true);
        break;
    case Kind::PathData:
        good = pathData(value);
        break;
    case Kind::FillRule:
        good = oneOf(value, {"nonzero", "evenodd"});
        break;
    case Kind::LineCap:
        good = oneOf(value, {"butt", "round", "square"});
        break;
    case Kind::LineJoin:
        good = oneOf(value, {"miter", "round", "bevel"});
        break;
    case Kind::GradUnits:
        good = oneOf(value, {"objectBoundingBox", "userSpaceOnUse"});
        break;
    case Kind::Spread:
        good = oneOf(value, {"pad", "reflect", "repeat"});
        break;
    case Kind::ViewBox:
        good = viewBox(value);
        if (good)
            rootHasViewBox_ = true;
        break;
    case Kind::Aspect:
        good = oneOf(value, {"none", "xMidYMid", "xMidYMid meet", "xMidYMid slice"});
        break;
    case Kind::Xmlns:
        good = value == "http://www.w3.org/2000/svg";
        break;
    case Kind::Version:
        good = oneOf(value, {"1.0", "1.1"});
        break;
    }
    if (good)
        return Error::Ok;
    return numbersOverflow_ ? Error::TooManyNumbers : Error::BadValue;
}

// <name : a letter, then letters, digits and - _ . : (a colon means a namespace prefix, refused later).
Error Checker::parseName(std::string_view &name)
{
    const std::size_t start = pos_;
    if (pos_ >= text_.size() || !isAlpha(text_[pos_]))
        return Error::Malformed;
    while (pos_ < text_.size()) {
        const char c = text_[pos_];
        if (!isAlpha(c) && !isDigit(c) && c != '-' && c != '_' && c != '.' && c != ':')
            break;
        ++pos_;
    }
    name = text_.substr(start, pos_ - start);
    return Error::Ok;
}

Error Checker::parseAttribute(El element, std::vector<std::string_view> &seen)
{
    std::string_view name;
    if (const Error err = parseName(name); err != Error::Ok)
        return err;
    if (name.find(':') != std::string_view::npos)
        return Error::Namespace;
    if (startsWith(name, "on"))
        return Error::EventAttribute;
    if (name == "href")
        return Error::ExternalReference;
    skipSpace();
    if (pos_ >= text_.size() || text_[pos_] != '=')
        return Error::Malformed;
    ++pos_;
    skipSpace();
    if (pos_ >= text_.size() || (text_[pos_] != '"' && text_[pos_] != '\''))
        return Error::Malformed;
    const char quote = text_[pos_++];
    const std::size_t end = text_.find(quote, pos_);
    if (end == std::string_view::npos)
        return Error::Malformed;
    const std::string_view value = text_.substr(pos_, end - pos_);
    pos_ = end + 1;
    if (value.find('<') != std::string_view::npos)
        return Error::Malformed;
    if (value.size() > MaxSvgAttributeBytes)
        return Error::TooBig;
    const AttrDef *def = findAttribute(element, name);
    if (def == nullptr)
        return Error::AttributeNotAllowed;
    for (const std::string_view earlier : seen) {
        if (earlier == name)
            return Error::DuplicateAttribute;
    }
    if (seen.size() >= MaxAttributesPerElement)
        return Error::AttributeNotAllowed;
    seen.push_back(name);
    return checkValue(element, *def, value);
}

Error Checker::parseAttributes(El element, bool &selfClosing)
{
    std::vector<std::string_view> seen;
    while (true) {
        const std::size_t before = pos_;
        skipSpace();
        if (pos_ >= text_.size())
            return Error::Malformed;
        const bool separated = pos_ > before;
        if (text_[pos_] == '>') {
            ++pos_;
            selfClosing = false;
            return Error::Ok;
        }
        if (text_[pos_] == '/') {
            if (pos_ + 1 >= text_.size() || text_[pos_ + 1] != '>')
                return Error::Malformed;
            pos_ += 2;
            selfClosing = true;
            return Error::Ok;
        }
        if (!separated)
            return Error::Malformed; // `<rect x="1"y="2">`
        if (const Error err = parseAttribute(element, seen); err != Error::Ok)
            return err;
    }
}

Error Checker::openElement(El element)
{
    if (++elements_ > MaxSvgElements)
        return Error::TooManyElements;
    if (open_.size() >= MaxSvgDepth)
        return Error::TooDeep;
    if (open_.empty()) {
        if (rootSeen_)
            return Error::Malformed;
        if (element != El::Svg)
            return Error::NotSvg;
        rootSeen_ = true;
    } else if (!mayContain(open_.back(), element)) {
        return Error::ElementMisplaced;
    }
    return Error::Ok;
}

Error Checker::closeElement(std::string_view name)
{
    if (open_.empty() || openNames_.back() != name)
        return Error::Malformed;
    open_.pop_back();
    openNames_.pop_back();
    if (open_.empty())
        rootClosed_ = true;
    return Error::Ok;
}

Error Checker::parseTag(Tag &tag)
{
    // pos_ is on '<'.
    ++pos_;
    tag.closing = pos_ < text_.size() && text_[pos_] == '/';
    if (tag.closing)
        ++pos_;
    if (const Error err = parseName(tag.name); err != Error::Ok)
        return err;
    if (tag.name.find(':') != std::string_view::npos)
        return Error::Namespace;
    tag.element = El::Svg;
    bool known = false;
    for (const ElementDef &def : Elements) {
        if (def.name == tag.name) {
            tag.element = def.element;
            known = true;
            break;
        }
    }
    if (!known)
        return Error::ElementNotAllowed;
    return Error::Ok;
}

Error Checker::parseDocument()
{
    while (true) {
        skipSpace();
        if (pos_ >= text_.size())
            return Error::Ok;
        if (text_[pos_] != '<')
            return Error::TextContent;
        if (rootClosed_)
            return Error::Malformed; // a second root, or anything after the root
        Tag tag{};
        if (const Error err = parseTag(tag); err != Error::Ok)
            return err;
        if (tag.closing) {
            skipSpace();
            if (pos_ >= text_.size() || text_[pos_] != '>')
                return Error::Malformed;
            ++pos_;
            if (const Error err = closeElement(tag.name); err != Error::Ok)
                return err;
            continue;
        }
        if (const Error err = openElement(tag.element); err != Error::Ok)
            return err;
        // The element is open while its attributes are read: an `id` or a `viewBox` is recorded for it.
        open_.push_back(tag.element);
        openNames_.push_back(tag.name);
        bool selfClosing = false;
        if (const Error err = parseAttributes(tag.element, selfClosing); err != Error::Ok)
            return err;
        if (tag.element == El::Svg && !rootHasViewBox_)
            return Error::NotSvg;
        if (selfClosing) {
            if (const Error err = closeElement(tag.name); err != Error::Ok)
                return err;
        }
    }
}

Error Checker::finish() const
{
    if (!rootSeen_ || !open_.empty())
        return Error::Malformed;
    for (const Reference &reference : references_) {
        bool found = false;
        for (const Identity &known : identities_) {
            if (known.id == reference.id && known.gradient) {
                found = true;
                break;
            }
        }
        if (!found)
            return Error::UnknownReference;
    }
    return Error::Ok;
}

Error Checker::check(std::string_view svg)
{
    if (svg.empty())
        return Error::Empty;
    if (svg.size() > MaxSvgTextureBytes)
        return Error::TooBig;
    for (const char c : svg) {
        const auto byte = static_cast<unsigned char>(c);
        const bool printable = byte >= 0x20 && byte <= 0x7E;
        if (!printable && c != '\t' && c != '\n' && c != '\r')
            return Error::BadCharacter;
    }
    if (svg.find('&') != std::string_view::npos)
        return Error::Entity;
    if (svg.find("<!") != std::string_view::npos || svg.find("<?") != std::string_view::npos)
        return Error::ForbiddenMarkup;
    text_ = svg;
    if (const Error err = parseDocument(); err != Error::Ok)
        return err;
    return finish();
}

} // namespace

SvgTextureCheck checkSvgTexture(std::string_view svg)
{
    Checker checker;
    return SvgTextureCheck{checker.check(svg)};
}

const char *svgTextureErrorText(SvgTextureError error)
{
    switch (error) {
    case Error::Ok:
        return "ok";
    case Error::Empty:
        return "the texture is empty";
    case Error::TooBig:
        return "the texture is too big";
    case Error::BadCharacter:
        return "the texture has a character that is not printable ASCII";
    case Error::ForbiddenMarkup:
        return "the texture has a declaration, comment, CDATA section or processing instruction";
    case Error::Entity:
        return "the texture has an entity";
    case Error::TextContent:
        return "the texture has text between its elements";
    case Error::Malformed:
        return "the texture is not well formed";
    case Error::NotSvg:
        return "the texture is not an svg element with a usable viewBox";
    case Error::ElementNotAllowed:
        return "the texture has an element that is not allowed";
    case Error::ElementMisplaced:
        return "the texture has an element where it may not be";
    case Error::Namespace:
        return "the texture uses a namespace prefix";
    case Error::AttributeNotAllowed:
        return "the texture has an attribute that is not allowed";
    case Error::EventAttribute:
        return "the texture has an event attribute";
    case Error::ExternalReference:
        return "the texture refers to something outside itself";
    case Error::DuplicateAttribute:
        return "the texture repeats an attribute";
    case Error::BadValue:
        return "the texture has an attribute value that is not allowed";
    case Error::UnknownReference:
        return "the texture refers to a gradient that does not exist, or repeats an id";
    case Error::TooDeep:
        return "the texture is nested too deeply";
    case Error::TooManyElements:
        return "the texture has too many elements";
    case Error::TooManyNumbers:
        return "the texture has too many numbers";
    }
    return "the texture is not valid";
}

} // namespace galleon::keyboard
