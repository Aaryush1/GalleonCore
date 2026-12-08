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

    colors: Object.keys(preview.leds).length > 0 ? preview.paintLeds(preview.leds) : preview.paint(preview.colour)
    enabled: false // a drawing to look at: no key is chosen here
    Accessible.name: qsTr("The keyboard in the colour of the effect at this moment")
}
