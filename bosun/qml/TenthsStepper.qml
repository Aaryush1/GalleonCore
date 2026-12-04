// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// A time in seconds changed by a tenth of a second at a time (the step the effect files are checked with), between two limits.
import QtQuick

Row {
    id: tenths
    property real seconds: 0
    property real lowest: 0
    property real highest: 60
    signal picked(real seconds)
    spacing: 8
    Pill {
        text: "−"
        enabledLook: tenths.seconds - 0.05 > tenths.lowest
        onClicked: tenths.picked(Math.round((tenths.seconds - 0.1) * 10) / 10)
    }
    Text {
        width: 70
        height: 32
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        color: "white"
        font.pixelSize: 15
        font.bold: true
        text: qsTr("%1 s").arg(tenths.seconds.toFixed(1))
    }
    Pill {
        text: "+"
        enabledLook: tenths.seconds + 0.05 < tenths.highest
        onClicked: tenths.picked(Math.round((tenths.seconds + 0.1) * 10) / 10)
    }
}
