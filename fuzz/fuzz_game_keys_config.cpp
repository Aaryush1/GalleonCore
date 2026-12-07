// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include <GameKeysConfig.h>

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <cstddef>
#include <cstdint>

// The keys that a game lights come from widgets.json, a file a person can edit: no input may crash the reader, what it accepts always passes the
// check of the model and survives being written and read again, and a profile that is not valid always loses its keys and its colour.
// Run: ./fuzz_game_keys_config -max_total_time=60
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size)
{
    using namespace galleond;
    const QByteArray bytes(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));

    // A colour: what is read is written back the same.
    if (const auto colour = parseGameColour(QString::fromUtf8(bytes))) {
        const auto again = parseGameColour(gameColourText(*colour));
        if (!again || !(*again == *colour))
            __builtin_trap();
    }

    // A file of profiles: the cleaned ones either hold valid keys, or hold none.
    const QJsonDocument document = QJsonDocument::fromJson(bytes);
    if (!document.isObject())
        return 0;
    const QVariantMap profiles = sanitizeGameProfiles(document.object().toVariantMap());
    for (auto it = profiles.cbegin(); it != profiles.cend(); ++it) {
        const QVariantMap profile = it.value().toMap();
        // The effect of a game is a name of the library or nothing: never a path, never kept when it is not valid, and independent of the keys.
        const auto effect = parseGameEffect(profile);
        if (profile.contains(QStringLiteral("effect")) && !effect)
            __builtin_trap(); // not valid, and not removed
        if (effect && (effect->contains(QLatin1Char('/')) || effect->contains(QLatin1Char('\\')) || effect->contains(QLatin1String(".."))
                       || !effect->endsWith(QLatin1String(".keys-fx")) || *effect == QLatin1String("active.keys-fx")))
            __builtin_trap();
        const auto keys = parseGameKeys(profile);
        if (!keys) {
            if (profile.contains(QStringLiteral("keys")) || profile.contains(QStringLiteral("colour")))
                __builtin_trap(); // not valid, and not removed
            continue;
        }
        if (galleon::keyboard::check(*keys).error != galleon::keyboard::GameKeysError::Ok)
            __builtin_trap();
        if (keys->keys.size() > static_cast<std::size_t>(galleon::keyboard::MaxGameKeys))
            __builtin_trap();
        const auto back = parseGameKeys(encodeGameKeys(*keys));
        if (!back || !(*back == *keys))
            __builtin_trap();
    }
    return 0;
}
