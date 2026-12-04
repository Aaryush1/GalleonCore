// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The fields of ONE keyboard effect (KeysFxEditor): name, length, keyframes (a time, a colour, fade or step), the glow and the ripple under the keys.
// Every change is made in C++ where the rules of the format are checked: a refused change is said, never kept. QML only presents and forwards.
// Nothing here reads a key press: a reaction is a colour and the settings of a glow or a ripple.
pragma ComponentBehavior: Bound
import QtQuick

Column {
    id: form

    // KeysFxEditor: editing, name, duration, loop, keyframes, glow*, ripple*, dirty, problem, set*/add/remove, save, saveAsCopy, close.
    property var editor: null
    // The answer of a request: the error ("" when done) and the message to show when it was done.
    signal answered(string error, string done)

    spacing: 10
    width: parent ? parent.width : 400

    // A time is changed by a tenth of a second at a time (the same step the file is checked with).
    component Tenths: Row {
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
            value: form.editor !== null ? form.editor.name : ""
            onEdited: text => {
                const why = form.editor.setName(text)
                if (why !== "")
                    form.answered(why, "")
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
        Tenths {
            objectName: "keysFxEditDuration"
            seconds: form.editor !== null ? form.editor.duration : 0
            lowest: 0.1
            onPicked: s => {
                const why = form.editor.setDuration(s)
                if (why !== "")
                    form.answered(why, "")
            }
        }
        Pill {
            objectName: "keysFxEditLoop"
            selected: form.editor !== null && form.editor.loop
            text: selected ? qsTr("Repeats") : qsTr("Plays once")
            onClicked: form.answered(form.editor.setLoop(!form.editor.loop), "")
        }
    }

    Text {
        color: "white"
        font.pixelSize: 14
        font.bold: true
        text: qsTr("Colours over time")
    }
    Repeater {
        model: form.editor !== null ? form.editor.keyframes : []
        Column {
            id: frame
            required property var modelData
            required property int index
            objectName: "keysFxKeyframe"
            spacing: 6
            Row {
                spacing: 8
                Text {
                    width: 24
                    anchors.verticalCenter: parent.verticalCenter
                    color: "#9aa0a6"
                    font.pixelSize: 13
                    text: String(frame.index + 1)
                }
                Tenths {
                    objectName: "keysFxKeyframeTime"
                    visible: frame.index > 0 // the first colour is always at the start
                    seconds: frame.modelData.at
                    onPicked: s => {
                        const why = form.editor.setKeyframeTime(frame.index, s)
                        if (why !== "")
                            form.answered(why, "")
                    }
                }
                Pill {
                    objectName: "keysFxKeyframeFade"
                    selected: frame.modelData.fade
                    text: selected ? qsTr("Fades in") : qsTr("Jumps to it")
                    onClicked: form.answered(form.editor.setKeyframeFade(frame.index, !frame.modelData.fade), "")
                }
                Pill {
                    objectName: "keysFxKeyframeRemove"
                    visible: frame.index > 0
                    danger: true
                    text: qsTr("Remove")
                    onClicked: form.answered(form.editor.removeKeyframe(frame.index), "")
                }
            }
            Swatches {
                objectName: "keysFxKeyframeColour"
                color: frame.modelData.colour
                onPicked: picked => form.answered(form.editor.setKeyframeColour(frame.index, picked), "")
            }
        }
    }
    Pill {
        objectName: "keysFxAddKeyframe"
        text: qsTr("Add a colour")
        onClicked: form.answered(form.editor.addKeyframe(), "")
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
            selected: form.editor !== null && form.editor.glowOn
            text: qsTr("Glow")
            onClicked: form.answered(form.editor.setGlow(!form.editor.glowOn, form.editor.glowColour), "")
        }
        Pill {
            objectName: "keysFxEditRipple"
            selected: form.editor !== null && form.editor.rippleOn
            text: qsTr("Ripple")
            onClicked: form.answered(form.editor.setRipple(!form.editor.rippleOn, form.editor.rippleColour, form.editor.rippleSpeed,
                                                           form.editor.rippleWidth, form.editor.rippleDuration), "")
        }
    }
    Swatches {
        objectName: "keysFxGlowColour"
        visible: form.editor !== null && form.editor.glowOn
        color: form.editor !== null ? form.editor.glowColour : ""
        onPicked: picked => form.answered(form.editor.setGlow(true, picked), "")
    }
    Column {
        visible: form.editor !== null && form.editor.rippleOn
        spacing: 8
        Swatches {
            objectName: "keysFxRippleColour"
            color: form.editor !== null ? form.editor.rippleColour : ""
            onPicked: picked => form.answered(form.editor.setRipple(true, picked, form.editor.rippleSpeed, form.editor.rippleWidth, form.editor.rippleDuration), "")
        }
        Row {
            spacing: 10
            Text { anchors.verticalCenter: parent.verticalCenter; color: "#c9ced6"; font.pixelSize: 13; text: qsTr("Speed") }
            Stepper {
                objectName: "keysFxRippleSpeed"
                value: form.editor !== null ? form.editor.rippleSpeed : 0
                from: 10; to: 1000; step: 10; unit: qsTr("mm/s")
                onPicked: v => form.answered(form.editor.setRipple(true, form.editor.rippleColour, v, form.editor.rippleWidth, form.editor.rippleDuration), "")
            }
        }
        Row {
            spacing: 10
            Text { anchors.verticalCenter: parent.verticalCenter; color: "#c9ced6"; font.pixelSize: 13; text: qsTr("Width") }
            Stepper {
                objectName: "keysFxRippleWidth"
                value: form.editor !== null ? form.editor.rippleWidth : 0
                from: 5; to: 200; step: 5; unit: qsTr("mm")
                onPicked: v => form.answered(form.editor.setRipple(true, form.editor.rippleColour, form.editor.rippleSpeed, v, form.editor.rippleDuration), "")
            }
        }
        Row {
            spacing: 10
            Text { anchors.verticalCenter: parent.verticalCenter; color: "#c9ced6"; font.pixelSize: 13; text: qsTr("Lasts") }
            Tenths {
                objectName: "keysFxRippleDuration"
                seconds: form.editor !== null ? form.editor.rippleDuration : 0
                lowest: 0.1
                highest: 10
                onPicked: s => {
                    const why = form.editor.setRipple(true, form.editor.rippleColour, form.editor.rippleSpeed, form.editor.rippleWidth, s)
                    if (why !== "")
                        form.answered(why, "")
                }
            }
        }
    }

    Text {
        objectName: "keysFxEditProblem"
        visible: form.editor !== null && form.editor.problem !== ""
        width: parent.width
        wrapMode: Text.Wrap
        color: "#d9a0a0"
        font.pixelSize: 13
        text: form.editor !== null ? form.editor.problem : ""
    }
    Row {
        spacing: 8
        Pill {
            objectName: "keysFxEditSave"
            enabledLook: form.editor !== null && form.editor.dirty && form.editor.problem === ""
            text: qsTr("Save")
            onClicked: form.answered(form.editor.save(), qsTr("The keyboard effect was saved."))
        }
        Pill {
            objectName: "keysFxEditSaveCopy"
            enabledLook: form.editor !== null && form.editor.problem === ""
            text: qsTr("Save as a copy")
            onClicked: form.answered(form.editor.saveAsCopy(), qsTr("The keyboard effect was saved as a copy."))
        }
        Pill {
            objectName: "keysFxEditClose"
            text: form.editor !== null && form.editor.dirty ? qsTr("Cancel") : qsTr("Close")
            onClicked: form.editor.close()
        }
    }
}
