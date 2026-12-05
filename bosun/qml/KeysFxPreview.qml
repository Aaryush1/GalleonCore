// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The keyboard drawing in the colours an effect has at one moment: one colour for every key (the base of the effect), or, when the parent gives `leds`, the colour
// of each key's own LED (an effect with pictures). Black is a key that is out.
// Drawing only: the colours come from the parent, nothing here reads a key press or talks to the keyboard.
import QtQuick

KeyboardMap {
    id: preview

    property string colour: "#000000" // "#rrggbb"
    // LED number (as a string) -> "#rrggbb". When it has anything in it the drawing is key by key, each key taking the colour of its LED, as the keyboard shows it.
    property var leds: ({})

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

    // Each cap takes the colour of its LED, and each section of the light strip that of its own.
    function paintLeds(scene) {
        const lit = ({})
        for (const cap of preview.map.caps) {
            const value = cap.led !== undefined ? scene[cap.led] : undefined
            if (value !== undefined && value !== "#000000") {
                for (const lamp of cap.lamps)
                    lit[lamp] = value
            }
        }
        for (const section of preview.map.strip.sections) {
            const value = scene[section.led]
            if (value !== undefined && value !== "#000000")
                lit[section.lamp] = value
        }
        return lit
    }

    colors: Object.keys(preview.leds).length > 0 ? preview.paintLeds(preview.leds) : preview.paint(preview.colour)
    enabled: false // a drawing to look at: no key is chosen here
    Accessible.name: qsTr("The keyboard in the colour of the effect at this moment")
}
