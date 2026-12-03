// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "KeysFxFile.h"

#include "GameKeysConfig.h"
#include "StrictJson.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>

namespace galleond {
namespace {

using namespace galleon::keyboard;

constexpr const char *FormatName = "galleon-keys-fx";
constexpr int FileVersion = 1;

KeysFxRead refused(const QString &why)
{
    return {std::nullopt, why};
}

QString at(const QString &what, qsizetype index)
{
    return QObject::tr("%1 number %2").arg(what).arg(index + 1);
}

// One keyframe: exactly "at" and "colour", and "blend" when it is not the default.
std::optional<KeysFxKeyframe> readKeyframe(const QJsonValue &value)
{
    if (!value.isObject())
        return std::nullopt;
    const QJsonObject object = value.toObject();
    const bool withBlend = object.contains(QStringLiteral("blend"));
    if (!hasExactlyKeys(object, withBlend ? QStringList{"at", "colour", "blend"} : QStringList{"at", "colour"}))
        return std::nullopt;
    const auto time = boundedNumber(object.value(QStringLiteral("at")), 0.0, MaxKeysFxSeconds);
    const auto colour = object.value(QStringLiteral("colour")).isString() ? parseGameColour(object.value(QStringLiteral("colour")).toString()) : std::nullopt;
    if (!time || !colour)
        return std::nullopt;
    KeysFxKeyframe frame{*time, *colour, KeysFxBlend::Step};
    if (withBlend) {
        const QJsonValue blend = object.value(QStringLiteral("blend"));
        if (blend == QStringLiteral("fade"))
            frame.blend = KeysFxBlend::Fade;
        else if (blend != QStringLiteral("step"))
            return std::nullopt;
    }
    return frame;
}

// One reaction: "on" is "keypress", "do" is "glow" (then only "colour") or "ripple" (then "colour", "speed", "width", "duration").
std::optional<KeysFxInstruction> readInstruction(const QJsonValue &value)
{
    if (!value.isObject())
        return std::nullopt;
    const QJsonObject object = value.toObject();
    if (object.value(QStringLiteral("on")) != QStringLiteral("keypress"))
        return std::nullopt;
    const QJsonValue action = object.value(QStringLiteral("do"));
    const bool ripple = action == QStringLiteral("ripple");
    if (!ripple && action != QStringLiteral("glow"))
        return std::nullopt;
    if (!hasExactlyKeys(object, ripple ? QStringList{"on", "do", "colour", "speed", "width", "duration"} : QStringList{"on", "do", "colour"}))
        return std::nullopt;
    const auto colour = object.value(QStringLiteral("colour")).isString() ? parseGameColour(object.value(QStringLiteral("colour")).toString()) : std::nullopt;
    if (!colour)
        return std::nullopt;
    KeysFxInstruction instruction;
    instruction.reaction = ripple ? KeysFxReaction::Ripple : KeysFxReaction::Glow;
    instruction.colour = *colour;
    if (ripple) {
        const auto speed = boundedNumber(object.value(QStringLiteral("speed")), MinRippleSpeed, MaxRippleSpeed);
        const auto width = boundedNumber(object.value(QStringLiteral("width")), MinRippleWidth, MaxRippleWidth);
        const auto seconds = boundedNumber(object.value(QStringLiteral("duration")), MinRippleSeconds, MaxRippleSeconds);
        if (!speed || !width || !seconds)
            return std::nullopt;
        instruction.ripple = RippleSettings{*speed, *width, *seconds};
    }
    return instruction;
}

QString reasonOf(const KeysFxCheck &result)
{
    switch (result.error) {
    case KeysFxError::Ok: return {};
    case KeysFxError::BadName: return QObject::tr("The name is 1 to %1 plain characters.").arg(MaxKeysFxNameBytes);
    case KeysFxError::BadDuration: return QObject::tr("The duration is more than 0 and at most %1 seconds.").arg(MaxKeysFxSeconds);
    case KeysFxError::NoKeyframes: return QObject::tr("The effect has no keyframe.");
    case KeysFxError::TooManyKeyframes: return QObject::tr("An effect has at most %1 keyframes.").arg(MaxKeysFxKeyframes);
    case KeysFxError::FirstKeyframeNotAtZero: return QObject::tr("The first keyframe is at 0 seconds.");
    case KeysFxError::KeyframesNotInOrder: return QObject::tr("The keyframes follow each other in time: %1 is not later than the one before.").arg(at(QObject::tr("keyframe"), static_cast<qsizetype>(result.index)));
    case KeysFxError::KeyframeAfterTheEnd: return QObject::tr("The keyframe is after the end of the effect: %1.").arg(at(QObject::tr("keyframe"), static_cast<qsizetype>(result.index)));
    case KeysFxError::TooManyInstructions: return QObject::tr("An effect has at most %1 reactions.").arg(MaxKeysFxInstructions);
    case KeysFxError::BadRipple: return QObject::tr("The settings of the ripple are not valid: %1.").arg(at(QObject::tr("reaction"), static_cast<qsizetype>(result.index)));
    }
    return QObject::tr("The effect is not valid.");
}

} // namespace

KeysFxRead readKeysFx(const QByteArray &bytes)
{
    if (static_cast<std::size_t>(bytes.size()) > MaxKeysFxFileBytes)
        return refused(QObject::tr("The file is larger than %1 KiB.").arg(MaxKeysFxFileBytes / 1024));
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return refused(QObject::tr("This is not a JSON object."));
    const QJsonObject root = document.object();
    if (!hasExactlyKeys(root, {"format", "version", "name", "duration", "loop", "keyframes", "instructions"}))
        return refused(QObject::tr("The file does not have exactly the parts of a keys effect."));
    if (root.value(QStringLiteral("format")) != QLatin1String(FormatName))
        return refused(QObject::tr("This is not a keys effect."));
    if (wholeNumber(root.value(QStringLiteral("version")), FileVersion, FileVersion) != FileVersion)
        return refused(QObject::tr("This version of the format is not known."));
    const QJsonValue name = root.value(QStringLiteral("name"));
    const auto duration = boundedNumber(root.value(QStringLiteral("duration")), 0.0, MaxKeysFxSeconds);
    const QJsonValue loop = root.value(QStringLiteral("loop"));
    const QJsonValue keyframes = root.value(QStringLiteral("keyframes"));
    const QJsonValue instructions = root.value(QStringLiteral("instructions"));
    if (!name.isString() || !duration || !loop.isBool() || !keyframes.isArray() || !instructions.isArray())
        return refused(QObject::tr("A part of the file is not of the right kind."));
    // the sizes are checked before anything is read from the lists
    if (static_cast<std::size_t>(keyframes.toArray().size()) > MaxKeysFxKeyframes)
        return refused(reasonOf({KeysFxError::TooManyKeyframes, 0}));
    if (static_cast<std::size_t>(instructions.toArray().size()) > MaxKeysFxInstructions)
        return refused(reasonOf({KeysFxError::TooManyInstructions, 0}));

    KeysFx effect;
    effect.name = name.toString().toStdString();
    effect.duration = *duration;
    effect.loop = loop.toBool();
    const QJsonArray frames = keyframes.toArray();
    for (qsizetype i = 0; i < frames.size(); ++i) {
        const auto frame = readKeyframe(frames.at(i));
        if (!frame)
            return refused(QObject::tr("This is not a valid keyframe: %1.").arg(at(QObject::tr("keyframe"), i)));
        effect.keyframes.push_back(*frame);
    }
    const QJsonArray rules = instructions.toArray();
    for (qsizetype i = 0; i < rules.size(); ++i) {
        const auto rule = readInstruction(rules.at(i));
        if (!rule)
            return refused(QObject::tr("This is not a valid reaction: %1.").arg(at(QObject::tr("reaction"), i)));
        effect.instructions.push_back(*rule);
    }
    const KeysFxCheck result = check(effect);
    if (result.error != KeysFxError::Ok)
        return refused(reasonOf(result));
    return {effect, {}};
}

QByteArray encodeKeysFx(const KeysFx &effect)
{
    if (check(effect).error != KeysFxError::Ok)
        return {};
    QJsonArray frames;
    for (const KeysFxKeyframe &frame : effect.keyframes) {
        QJsonObject object{{"at", frame.at}, {"colour", gameColourText(frame.colour)}};
        if (frame.blend == KeysFxBlend::Fade)
            object.insert(QStringLiteral("blend"), QStringLiteral("fade"));
        frames.push_back(object);
    }
    QJsonArray rules;
    for (const KeysFxInstruction &rule : effect.instructions) {
        QJsonObject object{{"on", QStringLiteral("keypress")}, {"colour", gameColourText(rule.colour)}};
        if (rule.reaction == KeysFxReaction::Ripple) {
            object.insert(QStringLiteral("do"), QStringLiteral("ripple"));
            object.insert(QStringLiteral("speed"), rule.ripple.speed);
            object.insert(QStringLiteral("width"), rule.ripple.width);
            object.insert(QStringLiteral("duration"), rule.ripple.duration);
        } else {
            object.insert(QStringLiteral("do"), QStringLiteral("glow"));
        }
        rules.push_back(object);
    }
    const QJsonObject root{{"format", QLatin1String(FormatName)}, {"version", FileVersion},         {"name", QString::fromStdString(effect.name)},
                           {"duration", effect.duration}, {"loop", effect.loop}, {"keyframes", frames}, {"instructions", rules}};
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

} // namespace galleond
