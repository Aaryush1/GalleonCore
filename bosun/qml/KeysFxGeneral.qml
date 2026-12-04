// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The general settings of ONE keyboard effect (KeysFxEditor): name, length, loop, and the glow and the ripple under the keys.
// Every change is made in C++ where the rules of the format are checked: a refused change is said, never kept. QML only presents and forwards.
// Nothing here reads a key press: a reaction is a colour and the settings of a glow or a ripple.
pragma ComponentBehavior: Bound
import QtQuick

Column {
    id: general

    property var editor: null // KeysFxEditor
    // The answer of a request: the error ("" when done) and the message to show when it was done.
    signal answered(string error, string done)

    spacing: 10

    Text {
        color: "white"
        font.pixelSize: 15
        font.bold: true
        text: qsTr("Edit the effect")
    }
    Row {
        spacing: 10
        Text {
            anchors.verticalCenter: parent.verticalCenter
            color: "#c9ced6"
            font.pixelSize: 13
            text: qsTr("Name")
        }
        Field {
            objectName: "keysFxEditName"
            width: 260
            maximumLength: 64
            value: general.editor !== null ? general.editor.name : ""
            onEdited: text => {
                const why = general.editor.setName(text)
                if (why !== "")
                    general.answered(why, "")
            }
        }
    }
    Row {
        spacing: 10
        Text {
            anchors.verticalCenter: parent.verticalCenter
            color: "#c9ced6"
            font.pixelSize: 13
            text: qsTr("Length")
        }
        TenthsStepper {
            objectName: "keysFxEditDuration"
            seconds: general.editor !== null ? general.editor.duration : 0
            lowest: 0.1
            onPicked: s => {
                const why = general.editor.setDuration(s)
                if (why !== "")
                    general.answered(why, "")
            }
        }
        Pill {
            objectName: "keysFxEditLoop"
            selected: general.editor !== null && general.editor.loop
            text: selected ? qsTr("Repeats") : qsTr("Plays once")
            onClicked: general.answered(general.editor.setLoop(!general.editor.loop), "")
        }
    }
    Text {
        color: "white"
        font.pixelSize: 14
        font.bold: true
        text: qsTr("Under the keys you press")
    }
    Row {
        spacing: 8
        Pill {
            objectName: "keysFxEditGlow"
            selected: general.editor !== null && general.editor.glowOn
            text: qsTr("Glow")
            onClicked: general.answered(general.editor.setGlow(!general.editor.glowOn, general.editor.glowColour), "")
        }
        Pill {
            objectName: "keysFxEditRipple"
            selected: general.editor !== null && general.editor.rippleOn
            text: qsTr("Ripple")
            onClicked: general.answered(general.editor.setRipple(!general.editor.rippleOn, general.editor.rippleColour, general.editor.rippleSpeed,
                                                                 general.editor.rippleWidth, general.editor.rippleDuration), "")
        }
    }
    Swatches {
        objectName: "keysFxGlowColour"
        visible: general.editor !== null && general.editor.glowOn
        color: general.editor !== null ? general.editor.glowColour : ""
        onPicked: picked => general.answered(general.editor.setGlow(true, picked), "")
    }
    Column {
        visible: general.editor !== null && general.editor.rippleOn
        spacing: 8
        Swatches {
            objectName: "keysFxRippleColour"
            color: general.editor !== null ? general.editor.rippleColour : ""
            onPicked: picked => general.answered(general.editor.setRipple(true, picked, general.editor.rippleSpeed, general.editor.rippleWidth, general.editor.rippleDuration), "")
        }
        Row {
            spacing: 10
            Text { anchors.verticalCenter: parent.verticalCenter; color: "#c9ced6"; font.pixelSize: 13; text: qsTr("Speed") }
            Stepper {
                objectName: "keysFxRippleSpeed"
                value: general.editor !== null ? general.editor.rippleSpeed : 0
                from: 10; to: 1000; step: 10; unit: qsTr("mm/s")
                onPicked: v => general.answered(general.editor.setRipple(true, general.editor.rippleColour, v, general.editor.rippleWidth, general.editor.rippleDuration), "")
            }
        }
        Row {
            spacing: 10
            Text { anchors.verticalCenter: parent.verticalCenter; color: "#c9ced6"; font.pixelSize: 13; text: qsTr("Width") }
            Stepper {
                objectName: "keysFxRippleWidth"
                value: general.editor !== null ? general.editor.rippleWidth : 0
                from: 5; to: 200; step: 5; unit: qsTr("mm")
                onPicked: v => general.answered(general.editor.setRipple(true, general.editor.rippleColour, general.editor.rippleSpeed, v, general.editor.rippleDuration), "")
            }
        }
        Row {
            spacing: 10
            Text { anchors.verticalCenter: parent.verticalCenter; color: "#c9ced6"; font.pixelSize: 13; text: qsTr("Lasts") }
            TenthsStepper {
                objectName: "keysFxRippleDuration"
                seconds: general.editor !== null ? general.editor.rippleDuration : 0
                lowest: 0.1
                highest: 10
                onPicked: s => {
                    const why = general.editor.setRipple(true, general.editor.rippleColour, general.editor.rippleSpeed, general.editor.rippleWidth, s)
                    if (why !== "")
                        general.answered(why, "")
                }
            }
        }
    }
}
