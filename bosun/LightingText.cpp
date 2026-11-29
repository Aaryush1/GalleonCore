// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "LightingText.h"

#include <QCoreApplication>
#include <QList>
#include <utility>

namespace bosun {

QString translatedLightingDetail(const QString &detail)
{
    const auto words = [](const char *text) { return QCoreApplication::translate("LightingText", text); };
    // Each sentence of daemon/LightingController.cpp and daemon/LightingWorker.h that is shown as the detail of a state, as it is written
    // there (the text is the key of the catalogs). The last one is added to another, with its leading space.
    const QList<std::pair<QString, QString>> known{
        {QStringLiteral("Another program is using the keyboard's lighting (the Web Hub?): nothing is sent until it has been quiet for a minute."),
         words("Another program is using the keyboard's lighting (the Web Hub?): nothing is sent until it has been quiet for a minute.")},
        {QStringLiteral("The lighting stopped after two failures in a row and gave the keys back."),
         words("The lighting stopped after two failures in a row and gave the keys back.")},
        {QStringLiteral("The keyboard is gone."), words("The keyboard is gone.")},
        {QStringLiteral("The keyboard could not be opened (plugged in? rights? another program?)."),
         words("The keyboard could not be opened (plugged in? rights? another program?).")},
        {QStringLiteral("The computer is shutting down: the lighting was stopped and the keys given back."),
         words("The computer is shutting down: the lighting was stopped and the keys given back.")},
        {QStringLiteral("The watchdog ended, so the keys are no longer protected: the lighting was stopped and the keys given back."),
         words("The watchdog ended, so the keys are no longer protected: the lighting was stopped and the keys given back.")},
        {QStringLiteral(" (the end of the session was not announced yet)"), words(" (the end of the session was not announced yet)")},
        {QStringLiteral("The keys were given back for the night; they are taken again on waking."),
         words("The keys were given back for the night; they are taken again on waking.")},
        {QStringLiteral("Waiting for the keyboard to come back after waking up."), words("Waiting for the keyboard to come back after waking up.")},
        {QStringLiteral("The keys could not be confirmed as given back. The watchdog keeps watching and gives them back when galleond ends."),
         words("The keys could not be confirmed as given back. The watchdog keeps watching and gives them back when galleond ends.")},
    };
    QString out;
    QString rest = detail;
    while (!rest.isEmpty()) {
        const auto match = std::ranges::find_if(known, [&rest](const auto &entry) { return rest.startsWith(entry.first); });
        if (match == known.end()) {
            out += rest; // not one of galleond's sentences: shown as it came
            break;
        }
        out += match->second;
        rest = rest.mid(match->first.size());
    }
    return out;
}

} // namespace bosun
