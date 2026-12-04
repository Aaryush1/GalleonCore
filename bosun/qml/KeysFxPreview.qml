// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The keyboard drawing in the colour an effect has at one moment (the base of the effect: every key the same colour; black is a key that is out).
// Drawing only: the colour comes from the parent, nothing here reads a key press or talks to the keyboard.
import QtQuick

KeyboardMap {
    id: preview

    property string colour: "#000000" // "#rrggbb"

    // A colour for every lamp, the light strip included, as the keyboard would show it.
    function paint(value) {
        const lit = ({})
        if (value === "#000000")
            return lit
        for (const lamp of preview.allLamps)
            lit[lamp] = value
        for (const section of preview.map.strip.sections)
            lit[section.lamp] = value
        return lit
    }

    colors: preview.paint(preview.colour)
    enabled: false // a drawing to look at: no key is chosen here
    Accessible.name: qsTr("The keyboard in the colour of the effect at this moment")
}
