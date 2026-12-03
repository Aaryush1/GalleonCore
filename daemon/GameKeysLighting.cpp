// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "GameKeysLighting.h"

namespace galleond {

GameKeysLighting::GameKeysLighting(Light light, Clear clear) : m_light(std::move(light)), m_clear(std::move(clear)) {}

void GameKeysLighting::show(const std::optional<galleon::keyboard::GameKeys> &keys)
{
    if (keys == m_wanted)
        return;
    m_wanted = keys;
    apply();
}

void GameKeysLighting::showAgain()
{
    if (m_wanted)
        apply();
}

void GameKeysLighting::apply()
{
    m_clear();
    if (!m_wanted || galleon::keyboard::check(*m_wanted).error != galleon::keyboard::GameKeysError::Ok)
        return;
    for (const std::string &key : m_wanted->keys)
        static_cast<void>(m_light(QString::fromStdString(key), m_wanted->colour.red, m_wanted->colour.green, m_wanted->colour.blue));
}

} // namespace galleond
