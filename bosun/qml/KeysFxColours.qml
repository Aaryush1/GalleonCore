// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The colours of ONE keyboard effect over time (KeysFxEditor): the strip of the whole effect, and under it the controls of the colour chosen on it
// (its time, fade or jump, its colour, removing it). Every change is made in C++ where the rules of the format are checked.
pragma ComponentBehavior: Bound
import QtQuick

Column {
    id: colours

    property var editor: null // KeysFxEditor
    // The answer of a request: the error ("" when done) and the message to show when it was done.
    signal answered(string error, string done)

    // The colour chosen on the strip, kept inside the list whatever is added or removed.
    property int current: 0
    readonly property var frames: colours.editor !== null ? colours.editor.keyframes : []
    readonly property int shown: Math.max(0, Math.min(colours.current, colours.frames.length - 1))
    readonly property var frame: colours.frames.length > 0 ? colours.frames[colours.shown] : null

    spacing: 10

    Text {
        color: "white"
        font.pixelSize: 15
        font.bold: true
        text: qsTr("Colours over time")
    }
    KeysFxTimeline {
        objectName: "keysFxTimeline"
        width: parent.width
        keyframes: colours.frames
        duration: colours.editor !== null ? colours.editor.duration : 1
        selected: colours.shown
        onChosen: index => colours.current = index
    }
    Text {
        objectName: "keysFxKeyframe"
        visible: colours.frame !== null
        color: "#c9ced6"
        font.pixelSize: 13
        text: colours.frame !== null ? qsTr("Colour %1 of %2").arg(colours.shown + 1).arg(colours.frames.length) : ""
    }
    Flow {
        visible: colours.frame !== null
        width: parent.width
        spacing: 8
        TenthsStepper {
            objectName: "keysFxKeyframeTime"
            visible: colours.shown > 0 // the first colour is always at the start
            seconds: colours.frame !== null ? colours.frame.at : 0
            onPicked: s => {
                const why = colours.editor.setKeyframeTime(colours.shown, s)
                if (why !== "")
                    colours.answered(why, "")
            }
        }
        Pill {
            objectName: "keysFxKeyframeFade"
            selected: colours.frame !== null && colours.frame.fade
            text: selected ? qsTr("Fades in") : qsTr("Jumps to it")
            onClicked: colours.answered(colours.editor.setKeyframeFade(colours.shown, !colours.frame.fade), "")
        }
        Pill {
            objectName: "keysFxKeyframeRemove"
            visible: colours.shown > 0
            danger: true
            text: qsTr("Remove")
            onClicked: colours.answered(colours.editor.removeKeyframe(colours.shown), "")
        }
    }
    Swatches {
        objectName: "keysFxKeyframeColour"
        visible: colours.frame !== null
        color: colours.frame !== null ? colours.frame.colour : ""
        onPicked: picked => colours.answered(colours.editor.setKeyframeColour(colours.shown, picked), "")
    }
    Pill {
        objectName: "keysFxAddKeyframe"
        text: qsTr("Add a colour")
        onClicked: {
            const why = colours.editor.addKeyframe()
            if (why === "")
                colours.current = colours.editor.keyframes.length - 1 // the new one is the one to set
            colours.answered(why, "")
        }
    }
}
