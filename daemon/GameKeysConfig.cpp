// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "GameKeysConfig.h"

#include "KeysFxFileName.h"

#include <galleon/keyboard/KeyIdentity.h>

#include <QMetaType>
#include <QObject>
#include <QStringList>
#include <QVariantList>

#include <algorithm>

namespace galleond {
namespace {

using galleon::keyboard::GameKeys;
using galleon::keyboard::Rgb;

// Two hexadecimal digits and nothing else: QString::toInt would also accept spaces and a sign.
std::optional<int> hexPair(QStringView text)
{
    if (text.size() != 2)
        return std::nullopt;
    int value = 0;
    for (const QChar character : text) {
        const char16_t unit = character.unicode();
        int digit = 0;
        if (unit >= u'0' && unit <= u'9')
            digit = unit - u'0';
        else if (unit >= u'a' && unit <= u'f')
            digit = 10 + (unit - u'a');
        else if (unit >= u'A' && unit <= u'F')
            digit = 10 + (unit - u'A');
        else
            return std::nullopt;
        value = value * 16 + digit;
    }
    return value;
}

} // namespace

QString gameProfileKey(const QString &process)
{
    QString key = process.trimmed().toLower();
    key.replace(QLatin1Char('\\'), QLatin1Char('/'));
    return key.section(QLatin1Char('/'), -1);
}

std::optional<Rgb> parseGameColour(const QString &text)
{
    if (text.size() != 7 || !text.startsWith(QLatin1Char('#')))
        return std::nullopt;
    const auto red = hexPair(QStringView(text).mid(1, 2));
    const auto green = hexPair(QStringView(text).mid(3, 2));
    const auto blue = hexPair(QStringView(text).mid(5, 2));
    if (!red || !green || !blue)
        return std::nullopt;
    return Rgb{static_cast<std::uint8_t>(*red), static_cast<std::uint8_t>(*green), static_cast<std::uint8_t>(*blue)};
}

QString gameColourText(Rgb colour)
{
    return QStringLiteral("#%1%2%3")
        .arg(colour.red, 2, 16, QLatin1Char('0'))
        .arg(colour.green, 2, 16, QLatin1Char('0'))
        .arg(colour.blue, 2, 16, QLatin1Char('0'));
}

std::optional<GameKeys> parseGameKeys(const QVariantMap &profile)
{
    const QVariant keysValue = profile.value(QStringLiteral("keys"));
    if (keysValue.typeId() != QMetaType::QVariantList)
        return std::nullopt;
    const QVariantList list = keysValue.toList();
    if (list.isEmpty() || list.size() > galleon::keyboard::MaxGameKeys)
        return std::nullopt;
    GameKeys keys;
    keys.keys.reserve(static_cast<std::size_t>(list.size()));
    for (const QVariant &item : list) {
        if (item.typeId() != QMetaType::QString)
            return std::nullopt;
        const QString name = item.toString();
        if (name.size() > MaxGameKeyNameChars)
            return std::nullopt;
        keys.keys.push_back(name.toStdString());
    }
    if (profile.contains(QStringLiteral("colour"))) {
        const QVariant colourValue = profile.value(QStringLiteral("colour"));
        if (colourValue.typeId() != QMetaType::QString)
            return std::nullopt;
        const auto colour = parseGameColour(colourValue.toString());
        if (!colour)
            return std::nullopt;
        keys.colour = *colour;
    }
    if (galleon::keyboard::check(keys).error != galleon::keyboard::GameKeysError::Ok)
        return std::nullopt;
    for (std::string &name : keys.keys) { // the names in their own form: "w" is "W"
        const auto usage = galleon::keyboard::hidUsageFromKeyName(name);
        const auto own = usage ? galleon::keyboard::keyName(*usage) : std::nullopt;
        if (!own)
            return std::nullopt;
        name = *own;
    }
    return keys;
}

std::optional<QString> parseGameEffect(const QVariantMap &profile)
{
    const QVariant value = profile.value(QStringLiteral("effect"));
    if (value.typeId() != QMetaType::QString)
        return std::nullopt;
    QString file = value.toString();
    if (!isSafeKeysFxFileName(file))
        return std::nullopt;
    return file;
}

QVariantMap encodeGameKeys(const GameKeys &keys)
{
    QVariantList names;
    for (const std::string &name : keys.keys)
        names.push_back(QString::fromStdString(name));
    return {{QStringLiteral("keys"), names}, {QStringLiteral("colour"), gameColourText(keys.colour)}};
}

QVariantMap sanitizeGameProfiles(QVariantMap profiles)
{
    for (auto it = profiles.begin(); it != profiles.end();) {
        if (it.value().typeId() != QMetaType::QVariantMap) {
            it = profiles.erase(it);
            continue;
        }
        QVariantMap profile = it.value().toMap();
        const bool has = profile.contains(QStringLiteral("keys")) || profile.contains(QStringLiteral("colour"));
        if (has && !parseGameKeys(profile)) {
            profile.remove(QStringLiteral("keys"));
            profile.remove(QStringLiteral("colour"));
            it.value() = profile;
        }
        if (profile.contains(QStringLiteral("effect")) && !parseGameEffect(profile)) {
            profile.remove(QStringLiteral("effect")); // not a name of the library: only the effect is lost
            it.value() = profile;
        }
        ++it;
    }
    return profiles;
}

bool isEmptyGameProfile(const QVariantMap &profile)
{
    return profile.value(QStringLiteral("keys")).toList().isEmpty() && profile.value(QStringLiteral("effect")).toString().isEmpty()
           && profile.value(QStringLiteral("title")).toString().isEmpty() && profile.value(QStringLiteral("image")).toString().isEmpty();
}

GameKeyToggle toggledGameKey(const QStringList &keys, const QString &name)
{
    if (name.size() > MaxGameKeyNameChars)
        return {keys, QObject::tr("This is not the name of a key.")};
    const auto usage = galleon::keyboard::hidUsageFromKeyName(name.toStdString());
    if (!usage)
        return {keys, QObject::tr("This is not the name of a key.")};
    const auto canonical = galleon::keyboard::keyName(*usage);
    if (!canonical)
        return {keys, QObject::tr("This is not the name of a key.")};
    const QString own = QString::fromLatin1(*canonical);
    const galleon::keyboard::HidUsage wanted = *usage;
    QStringList result = keys;
    for (qsizetype i = 0; i < result.size(); ++i) {
        const auto other = galleon::keyboard::hidUsageFromKeyName(result.at(i).toStdString());
        if (other && *other == wanted) {
            result.removeAt(i);
            return {result, {}};
        }
    }
    if (result.size() >= galleon::keyboard::MaxGameKeys)
        return {keys, QObject::tr("A game lights at most %1 keys.").arg(galleon::keyboard::MaxGameKeys)};
    result.push_back(own);
    return {result, {}};
}

QStringList fpsGameKeyNames()
{
    QStringList names;
    for (const std::string &key : galleon::keyboard::fpsKeys())
        names.push_back(QString::fromStdString(key));
    return names;
}

QString gameKeyNameOfUsage(int usage)
{
    if (usage < 0 || usage > 0xFFFF)
        return {};
    const auto name = galleon::keyboard::keyName(static_cast<galleon::keyboard::HidUsage>(usage));
    return name ? QString::fromLatin1(*name) : QString();
}

namespace {
// Two titles name the same game when they have the same letters and digits, whatever the
// capitals, spaces or punctuation: "Medal of Honor: Allied Assault" (a launcher) and
// "Medal Of Honor - Allied Assault" (the name of the running program).
QString titleIdentity(const QString &title)
{
    QString identity;
    for (const QChar c : title) {
        if (c.isLetterOrNumber())
            identity += c.toLower();
    }
    return identity.isEmpty() ? title.trimmed().toLower() : identity;
}
} // namespace

QList<GameMenuEntry> gameMenuEntries(const QVariantMap &profiles, const QString &runningProcess, const QString &runningTitle, const QStringList &installedTitles)
{
    QList<GameMenuEntry> entries;
    const auto entryOf = [&entries](const QString &id) -> GameMenuEntry * {
        for (GameMenuEntry &entry : entries) {
            if (entry.id == id)
                return &entry;
        }
        return nullptr;
    };
    for (auto it = profiles.cbegin(); it != profiles.cend(); ++it) {
        const QString title = it.value().toMap().value(QStringLiteral("title")).toString().trimmed();
        const QString id = title.isEmpty() ? it.key() : titleIdentity(title);
        GameMenuEntry *entry = entryOf(id);
        if (entry == nullptr) {
            entries.push_back({id, title.isEmpty() ? it.key() : title, {}, false});
            entry = &entries.last();
        }
        entry->processes.push_back(it.key());
    }
    for (const QString &installed : installedTitles) {
        const QString title = installed.trimmed();
        if (!title.isEmpty() && entryOf(titleIdentity(title)) == nullptr)
            entries.push_back({titleIdentity(title), title, {}, false});
    }
    const QString running = gameProfileKey(runningProcess);
    if (!running.isEmpty()) {
        GameMenuEntry *owner = nullptr;
        for (GameMenuEntry &entry : entries) {
            if (entry.processes.contains(running))
                owner = &entry;
        }
        const QString title = runningTitle.trimmed();
        if (owner == nullptr && !title.isEmpty())
            owner = entryOf(titleIdentity(title));
        if (owner == nullptr) {
            entries.push_back({title.isEmpty() ? running : titleIdentity(title), title.isEmpty() ? running : title, {}, false});
            owner = &entries.last();
        }
        if (!owner->processes.contains(running))
            owner->processes.push_back(running);
        owner->running = true;
    }
    for (GameMenuEntry &entry : entries)
        entry.processes.sort();
    std::ranges::sort(entries, [](const GameMenuEntry &a, const GameMenuEntry &b) {
        const int order = QString::compare(a.label, b.label, Qt::CaseInsensitive);
        return order != 0 ? order < 0 : a.id < b.id;
    });
    return entries;
}

QString gameTitleProfileKey(const QString &title)
{
    return QStringLiteral("game:") + titleIdentity(title);
}

std::optional<galleon::keyboard::GameKeys> gameKeysForRunning(const QVariantMap &profiles, const QString &process, const QString &title)
{
    if (const auto own = parseGameKeys(profiles.value(gameProfileKey(process)).toMap()))
        return own;
    const QString wanted = titleIdentity(title);
    if (title.trimmed().isEmpty())
        return std::nullopt;
    for (auto it = profiles.cbegin(); it != profiles.cend(); ++it) {
        const QVariantMap profile = it.value().toMap();
        if (titleIdentity(profile.value(QStringLiteral("title")).toString()) != wanted)
            continue;
        if (const auto keys = parseGameKeys(profile))
            return keys;
    }
    return std::nullopt;
}

std::optional<QString> gameEffectForRunning(const QVariantMap &profiles, const QString &process, const QString &title)
{
    if (const auto own = parseGameEffect(profiles.value(gameProfileKey(process)).toMap()))
        return own;
    if (title.trimmed().isEmpty())
        return std::nullopt;
    const QString wanted = titleIdentity(title);
    for (auto it = profiles.cbegin(); it != profiles.cend(); ++it) {
        const QVariantMap profile = it.value().toMap();
        if (titleIdentity(profile.value(QStringLiteral("title")).toString()) != wanted)
            continue;
        if (const auto effect = parseGameEffect(profile))
            return effect;
    }
    return std::nullopt;
}

} // namespace galleond
