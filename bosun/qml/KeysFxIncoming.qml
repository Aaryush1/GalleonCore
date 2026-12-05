// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later
pragma ComponentBehavior: Bound
import QtQuick

// The question asked when a keyboard effect arrives as a file (a double click on a .keys-fx file): what the file holds, as the strict reader understood it, and whether to
// add it. Nothing is added before the person says yes; a file that was refused says why. The effect is never played by this: it joins the list, and the person chooses it.
Rectangle {
    id: panel
    objectName: "keysFxIncoming"
    property var store: null
    readonly property var info: store ? store.incoming : ({})
    readonly property bool refused: info.error !== undefined
    property string problem: ""
    signal added(string name)
    visible: store !== null && Object.keys(info).length > 0
    color: "#aa000000"
    z: 110
    focus: visible
    onVisibleChanged: if (!visible) problem = ""
    Keys.onEscapePressed: panel.store.dismissIncoming()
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
                objectName: "keysFxIncomingTitle"
                width: parent.width; wrapMode: Text.WordWrap; color: "white"; font.pixelSize: 22; font.bold: true
                text: panel.refused ? qsTr("This file cannot be used") : qsTr("Add this keyboard effect?")
            }
            Text {
                objectName: "keysFxIncomingName"
                visible: !panel.refused
                width: parent.width; wrapMode: Text.WordWrap; textFormat: Text.PlainText; color: "#9be7a0"; font.pixelSize: 18
                text: panel.refused ? "" : panel.info.name
            }
            Text {
                objectName: "keysFxIncomingDetails"
                visible: !panel.refused
                width: parent.width; wrapMode: Text.WordWrap; color: "#c9ced6"; font.pixelSize: 15
                text: panel.refused ? "" : qsTr("%1 s · %2 colours · %3 pictures · %4")
                          .arg(panel.info.duration).arg(panel.info.keyframes).arg(panel.info.pictures)
                          .arg(panel.info.loop ? qsTr("repeats") : qsTr("plays once"))
            }
            Text {
                objectName: "keysFxIncomingTaken"
                visible: !panel.refused && panel.info.taken === true
                width: parent.width; wrapMode: Text.WordWrap; textFormat: Text.PlainText; color: "#ffcc80"; font.pixelSize: 15
                text: panel.refused || panel.info.taken !== true ? ""
                      : qsTr("An effect called “%1” is already there. This one is added as “%2”; yours is not touched.").arg(panel.info.originalName).arg(panel.info.name)
            }
            Text {
                visible: !panel.refused
                width: parent.width; wrapMode: Text.WordWrap; color: "#9aa1ab"; font.pixelSize: 13
                text: qsTr("The effect is only added to your list. It does not play until you choose it.")
            }
            Text {
                objectName: "keysFxIncomingError"
                visible: panel.refused
                width: parent.width; wrapMode: Text.WordWrap; textFormat: Text.PlainText; color: "#ef9a9a"; font.pixelSize: 15
                text: panel.refused ? panel.info.error : ""
            }
            Text {
                objectName: "keysFxIncomingProblem"
                visible: panel.problem !== ""
                width: parent.width; wrapMode: Text.WordWrap; textFormat: Text.PlainText; color: "#ef9a9a"; font.pixelSize: 15
                text: panel.problem
            }
            Row {
                spacing: 10
                Pill {
                    objectName: "keysFxIncomingAdd"
                    visible: !panel.refused
                    text: qsTr("Add")
                    selected: true
                    onClicked: {
                        const name = panel.info.name
                        const why = panel.store.confirmIncoming()
                        if (why === "") panel.added(name)
                        else panel.problem = why
                    }
                }
                Pill {
                    objectName: "keysFxIncomingCancel"
                    text: panel.refused ? qsTr("Close") : qsTr("Cancel")
                    onClicked: panel.store.dismissIncoming()
                }
            }
        }
    }
}
