// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The colours of ONE keyboard effect over time (KeysFxEditor): the strip of the whole effect, and under it the controls of the colour chosen on it
// (its time, fade or jump, its colour, removing it). Every change is made in C++ where the rules of the format are checked.
pragma ComponentBehavior: Bound
import QtQuick

Column {
    id: colours

    property var editor: null // KeysFxEditor
    property var module: null // what the module shows ({name, color, tileSource}), from the one state of the window
    // The native file chooser (FilePicker); null in a test without it: pictures are then not offered.
    property var filePicker: null
    // The answer of a request: the error ("" when done) and the message to show when it was done.
    signal answered(string error, string done)

    // The colour chosen on the strip, kept inside the list whatever is added or removed.
    property int current: 0
    readonly property var frames: colours.editor !== null ? colours.editor.keyframes : []
    readonly property int shown: Math.max(0, Math.min(colours.current, colours.frames.length - 1))
    readonly property var textures: colours.editor !== null ? colours.editor.textures : []
    readonly property var frame: colours.frames.length > 0 ? colours.frames[colours.shown] : null

    spacing: 10

    // The preview plays the effect from its start whenever it is on screen: the seconds since it started, and the colour the draft has then.
    property real clock: 0
    readonly property bool previewing: colours.visible && colours.editor !== null && colours.editor.editing
    property real startedAt: 0
    onPreviewingChanged: if (colours.previewing) { colours.startedAt = Date.now(); colours.clock = 0 }
    Timer {
        objectName: "keysFxPreviewClock"
        interval: 50 // the step of the effects, the same as the keyboard's
        repeat: true
        running: colours.previewing
        onTriggered: colours.clock = (Date.now() - colours.startedAt) / 1000
    }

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
        loop: colours.editor !== null && colours.editor.loop
        playhead: colours.previewing ? (colours.editor.loop ? colours.clock % colours.editor.duration : Math.min(colours.clock, colours.editor.duration)) : -1
        selected: colours.shown
        onChosen: index => colours.current = index
    }
    KeysFxPreview {
        objectName: "keysFxPreview"
        width: Math.min(parent.width, 760)
        themeName: colours.module ? colours.module.name : ""
        themeColor: colours.module ? colours.module.color : "#9aa0a6"
        tileSource: colours.module ? colours.module.tileSource : null
        colour: colours.previewing ? colours.editor.colourAt(colours.clock) : "#000000"
        leds: colours.previewing && colours.editor.usesTextures ? colours.editor.ledColoursAt(colours.clock) : ({})
    }
    Text {
        width: parent.width
        wrapMode: Text.Wrap
        color: "#9aa0a6"
        font.pixelSize: 12
        text: qsTr("The drawing plays the colours and the pictures of the effect. The glow and the ripple show on the keyboard itself, under the keys you press.")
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
            text: selected ? qsTr("Fades to the next") : qsTr("Jumps to the next")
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
    Text {
        objectName: "keysFxPictureChoiceTitle"
        visible: colours.frame !== null && colours.textures.length > 0
        color: "#c9ced6"
        font.pixelSize: 13
        text: qsTr("Picture over this colour")
    }
    Flow {
        objectName: "keysFxPictureChoice"
        visible: colours.frame !== null && colours.textures.length > 0
        width: parent.width
        spacing: 8
        Pill {
            objectName: "keysFxKeyframePictureNone"
            text: qsTr("None")
            selected: colours.frame !== null && colours.frame.texture === ""
            onClicked: colours.answered(colours.editor.setKeyframeTexture(colours.shown, ""), "")
        }
        Repeater {
            model: colours.textures
            Pill {
                id: choice
                required property var modelData
                objectName: "keysFxKeyframePicture"
                text: choice.modelData.id
                selected: colours.frame !== null && colours.frame.texture === choice.modelData.id
                onClicked: colours.answered(colours.editor.setKeyframeTexture(colours.shown, choice.modelData.id), "")
            }
        }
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
    Text {
        color: "white"
        font.pixelSize: 15
        font.bold: true
        text: qsTr("Pictures")
    }
    Text {
        width: parent.width
        wrapMode: Text.Wrap
        color: "#9aa0a6"
        font.pixelSize: 12
        text: qsTr("A picture is a simple SVG file: shapes, strokes and gradients only. It is stretched over the keyboard and shown over the colour it is given to, which stays as the background. At most four pictures.")
    }
    Repeater {
        model: colours.textures
        Row {
            id: picture
            required property var modelData
            required property int index
            objectName: "keysFxPicture"
            spacing: 8
            Text {
                anchors.verticalCenter: parent.verticalCenter
                color: "#c9ced6"
                font.pixelSize: 13
                text: picture.modelData.used ? qsTr("%1 (used)").arg(picture.modelData.id) : picture.modelData.id
            }
            Pill {
                objectName: "keysFxPictureRemove"
                danger: true
                text: qsTr("Remove")
                onClicked: colours.answered(colours.editor.removeTexture(picture.index), "")
            }
        }
    }
    Pill {
        objectName: "keysFxAddPicture"
        visible: colours.filePicker !== null
        text: qsTr("Add a picture…")
        onClicked: {
            const path = colours.filePicker.svgOpen()
            if (path !== "")
                colours.answered(colours.editor.addTexture(path), qsTr("The picture was added. Choose it under a colour."))
        }
    }
}
