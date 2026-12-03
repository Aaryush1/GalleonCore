// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "galleon/keyboard/GameKeys.h"

#include <algorithm>
#include <set>

namespace galleon::keyboard {

std::vector<std::string> fpsKeys()
{
    return {"W", "A", "S", "D"};
}

GameKeysCheck check(const GameKeys &keys)
{
    if (keys.keys.empty())
        return {GameKeysError::Empty, {}};
    if (keys.keys.size() > static_cast<std::size_t>(MaxGameKeys))
        return {GameKeysError::TooMany, {}};
    std::set<HidUsage> seen;
    for (const std::string &name : keys.keys) {
        const std::optional<HidUsage> usage = hidUsageFromKeyName(name);
        if (!usage)
            return {GameKeysError::UnknownKey, name};
        if (!seen.insert(*usage).second)
            return {GameKeysError::DuplicateKey, name};
    }
    return {};
}

std::optional<ResolvedGameKeys> resolveGameKeys(const GameKeys &keys,
                                                const std::function<std::optional<std::uint16_t>(HidUsage)> &ledForUsage)
{
    if (check(keys).error != GameKeysError::Ok || !ledForUsage)
        return std::nullopt;
    ResolvedGameKeys resolved;
    for (const std::string &name : keys.keys) {
        const std::optional<HidUsage> usage = hidUsageFromKeyName(name); // known: check() passed
        const std::optional<std::uint16_t> led = usage ? ledForUsage(*usage) : std::nullopt;
        if (!led) {
            resolved.unmeasured.push_back(name);
            continue;
        }
        if (std::ranges::find(resolved.leds, *led) == resolved.leds.end())
            resolved.leds.push_back(*led);
    }
    return resolved;
}

} // namespace galleon::keyboard
