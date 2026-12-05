// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The question asked when a theme arrives as a file (a double click on a .gctheme file): what the file holds, as the validation understood it, and whether to install it.
// Nothing is installed before the person says yes; a file that was refused says why. The dial settings of a theme are shared by every tab, so they are applied only when
// the box is ticked, and it starts unticked.
Rectangle {
    id: panel
    objectName: "themeIncoming"
    property var offer: null
    readonly property var info: offer ? offer.incoming : ({})
    readonly property bool refused: info.error !== undefined
    property bool useDials: false
    property string problem: ""
    // "1 wallpaper", never "1 wallpapers": a count of one has its own wording in every language
    function counted(n, one, many) { return n === 1 ? one : many.arg(n) }
    readonly property string contents: counted(info.keys, qsTr("1 key"), qsTr("%1 keys")) + " · "
                                       + counted(info.pictures, qsTr("1 picture"), qsTr("%1 pictures")) + " · "
                                       + counted(info.wallpapers, qsTr("1 wallpaper"), qsTr("%1 wallpapers"))
    signal installed(string name, string warnings)
    visible: offer !== null && Object.keys(info).length > 0
    color: "#aa000000"
    z: 110
    focus: visible
    onVisibleChanged: { problem = ""; useDials = false }
    Keys.onEscapePressed: panel.offer.dismiss()
    MouseArea { anchors.fill: parent } // the question is answered with its buttons, not by a click beside it
    Rectangle {
        anchors.centerIn: parent
        width: Math.min(640, panel.width - 60)
        height: contents.height + 48
        radius: 12
        color: "#202328"
        border.color: "#505760"
        Column {
            id: contents
            x: 24; y: 24; width: parent.width - 48
            spacing: 14
            Text {
                objectName: "themeIncomingTitle"
                width: parent.width; wrapMode: Text.WordWrap; color: "white"; font.pixelSize: 22; font.bold: true
                text: panel.refused ? qsTr("This file cannot be used") : qsTr("Install this theme?")
            }
            Text {
                objectName: "themeIncomingName"
                visible: !panel.refused
                width: parent.width; wrapMode: Text.WordWrap; textFormat: Text.PlainText; color: "#9be7a0"; font.pixelSize: 18
                text: panel.refused ? "" : panel.info.name
            }
            Text {
                objectName: "themeIncomingDetails"
                visible: !panel.refused
                width: parent.width; wrapMode: Text.WordWrap; textFormat: Text.PlainText; color: "#c9ced6"; font.pixelSize: 15
                text: panel.refused ? "" : panel.contents
                          + "\n" + qsTr("By %1 · licence %2").arg(panel.info.author || qsTr("unknown")).arg(panel.info.license)
                          + (panel.info.description ? "\n" + panel.info.description : "")
            }
            Text {
                objectName: "themeIncomingWarnings"
                visible: !panel.refused && panel.info.warnings.length > 0
                width: parent.width; wrapMode: Text.WordWrap; textFormat: Text.PlainText; color: "#ffcc80"; font.pixelSize: 14
                text: panel.refused ? "" : panel.info.warnings.join(" · ")
            }
            Text {
                visible: !panel.refused
                width: parent.width; wrapMode: Text.WordWrap; color: "#9aa1ab"; font.pixelSize: 13
                text: qsTr("It is added as a new tab. Nothing you have is replaced: a name that is taken gets a number.")
            }
            Pill {
                objectName: "themeIncomingDials"
                visible: !panel.refused && panel.info.hasDials === true
                text: panel.useDials ? qsTr("✓ Use its dial settings too") : qsTr("Use its dial settings too")
                selected: panel.useDials
                onClicked: panel.useDials = !panel.useDials
            }
            Text {
                objectName: "themeIncomingError"
                visible: panel.refused
                width: parent.width; wrapMode: Text.WordWrap; textFormat: Text.PlainText; color: "#ef9a9a"; font.pixelSize: 15
                text: panel.refused ? panel.info.error : ""
            }
            Text {
                objectName: "themeIncomingProblem"
                visible: panel.problem !== ""
                width: parent.width; wrapMode: Text.WordWrap; textFormat: Text.PlainText; color: "#ef9a9a"; font.pixelSize: 15
                text: panel.problem
            }
            Row {
                spacing: 10
                Pill {
                    objectName: "themeIncomingInstall"
                    visible: !panel.refused
                    text: qsTr("Install")
                    selected: true
                    onClicked: {
                        const name = panel.info.name
                        const answer = panel.offer.confirm(panel.useDials)
                        if (answer.ok) panel.installed(name, answer.warnings.join(" · "))
                        else panel.problem = answer.errors.slice(0, 3).join(" · ")
                    }
                }
                Pill {
                    objectName: "themeIncomingCancel"
                    text: panel.refused ? qsTr("Close") : qsTr("Cancel")
                    onClicked: panel.offer.dismiss()
                }
            }
        }
    }
}
