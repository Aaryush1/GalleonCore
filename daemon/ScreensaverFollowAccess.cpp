// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ScreensaverFollowAccess.h"

#include "AtomicFile.h"
#include "StrictJson.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QStringList>

#include <algorithm>

namespace galleond {
namespace {

void explain(QString *why, const QString &reason)
{
    if (why != nullptr)
        *why = reason;
}

} // namespace

QByteArray encodeScreensaverFollowChoice(const ScreensaverFollowChoice &choice)
{
    QJsonObject object;
    object.insert(QStringLiteral("version"), 1);
    object.insert(QStringLiteral("allow"), choice.allow);
    object.insert(QStringLiteral("variation"), std::clamp(choice.variation, 0, MaxFollowVariationPercent));
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

std::optional<ScreensaverFollowChoice> parseScreensaverFollowChoice(const QByteArray &bytes, QString *why)
{
    if (bytes.isEmpty() || bytes.size() > MaxScreensaverFollowBytes) {
        explain(why, QStringLiteral("the file is empty or too large"));
        return std::nullopt;
    }
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        explain(why, QStringLiteral("not a JSON object"));
        return std::nullopt;
    }
    const QJsonObject object = document.object();
    if (!wholeNumber(object.value(QStringLiteral("version")), 1, 1)) {
        explain(why, QStringLiteral("an unknown version"));
        return std::nullopt;
    }
    if (!hasExactlyKeys(object, {QStringLiteral("version"), QStringLiteral("allow"), QStringLiteral("variation")})) {
        explain(why, QStringLiteral("unexpected or missing keys"));
        return std::nullopt;
    }
    if (!object.value(QStringLiteral("allow")).isBool()) {
        explain(why, QStringLiteral("allow is not true or false"));
        return std::nullopt;
    }
    const auto variation = wholeNumber(object.value(QStringLiteral("variation")), 0, MaxFollowVariationPercent);
    if (!variation) {
        explain(why, QStringLiteral("variation is not a whole number within its bounds"));
        return std::nullopt;
    }
    ScreensaverFollowChoice choice;
    choice.allow = object.value(QStringLiteral("allow")).toBool();
    choice.variation = *variation;
    return choice;
}

QString screensaverFollowPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/galleoncore/screensaver-follow.json");
}

bool writeScreensaverFollowChoice(const QString &path, const ScreensaverFollowChoice &choice)
{
    return writeFileAtomically(path, encodeScreensaverFollowChoice(choice));
}

ScreensaverFollowChoice screensaverFollowChoice(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return parseScreensaverFollowChoice(file.read(MaxScreensaverFollowBytes + 1)).value_or(ScreensaverFollowChoice{});
}

} // namespace galleond
