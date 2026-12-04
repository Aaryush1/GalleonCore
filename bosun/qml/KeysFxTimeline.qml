// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The colours of an effect over time, drawn as one horizontal strip from 0 to the length of the effect: each colour is held up to the next one, or
// fades into it when it "fades to the next" (the last one fades towards the first when the effect repeats, as galleond plays it). A marker under the
// strip stands for each colour; choosing one selects it for the controls next to it. A thin line shows where the preview is.
// Pure presentation of what KeysFxEditor holds: nothing is changed here.
pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: line

    property var keyframes: [] // [{at, colour, fade}, ...] in the order of time
    property real duration: 1  // seconds
    property bool loop: false  // the effect repeats
    property real playhead: -1 // seconds, where the preview is; -1 for none
    property int selected: 0
    signal chosen(int index)

    height: 82

    readonly property real span: Math.max(0.1, line.duration)

    Rectangle {
        id: strip
        objectName: "keysFxTimelineStrip"
        y: 4
        width: parent.width
        height: 34
        radius: 6
        color: "#2a2d33"
        border.width: 1
        border.color: "#66ffffff"
        clip: true
        Repeater {
            model: line.keyframes
            Rectangle {
                id: segment
                required property var modelData
                required property int index
                readonly property var following: segment.index + 1 < line.keyframes.length ? line.keyframes[segment.index + 1] : null
                // The colour this one fades to: the next one, or the first when the effect repeats; none when it jumps or has nothing to go to.
                readonly property var target: !segment.modelData.fade ? null : segment.following !== null ? segment.following : (line.loop ? line.keyframes[0] : null)
                x: segment.modelData.at / line.span * strip.width
                width: Math.max(1, ((segment.following !== null ? segment.following.at : line.duration) - segment.modelData.at) / line.span * strip.width)
                height: strip.height
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: segment.modelData.colour }
                    GradientStop { position: 1; color: segment.target !== null ? segment.target.colour : segment.modelData.colour }
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: line.chosen(segment.index)
                }
            }
        }
    }
    Rectangle {
        objectName: "keysFxPlayhead"
        visible: line.playhead >= 0
        x: Math.min(line.width - 2, Math.max(0, Math.min(line.playhead, line.duration) / line.span * line.width - 1))
        y: strip.y - 3
        width: 2
        height: strip.height + 6
        color: "white"
    }
    Repeater {
        model: line.keyframes
        Item {
            id: marker
            required property var modelData
            required property int index
            objectName: "keysFxMarker"
            readonly property bool current: marker.index === line.selected
            x: Math.min(line.width - width, Math.max(0, marker.modelData.at / line.span * line.width - width / 2))
            y: strip.y + strip.height + 4
            width: 22
            height: 22
            Rectangle {
                anchors.fill: parent
                radius: 11
                color: marker.modelData.colour
                border.width: marker.current ? 3 : 1
                border.color: marker.current ? "white" : "#99ffffff"
            }
            Text {
                anchors.centerIn: parent
                color: "#202225"
                font.pixelSize: 11
                font.bold: true
                text: String(marker.index + 1)
            }
            MouseArea {
                anchors.fill: parent
                onClicked: line.chosen(marker.index)
            }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Colour %1 at %2 s").arg(marker.index + 1).arg(marker.modelData.at.toFixed(1))
        }
    }
    Text {
        x: 0
        y: strip.y + strip.height + 30
        color: "#9aa0a6"
        font.pixelSize: 12
        text: qsTr("0 s")
    }
    Text {
        x: line.width - width
        y: strip.y + strip.height + 30
        color: "#9aa0a6"
        font.pixelSize: 12
        text: qsTr("%1 s").arg(line.duration.toFixed(1))
    }
}
