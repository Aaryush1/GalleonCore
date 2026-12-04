// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// One entry of the left bar of the keyboard tab: a mode (who drives the keys), what it holds in a line, and whether it is the one in force now.
// Choosing an entry only shows its page; it switches nothing on the keyboard.
import QtQuick

Rectangle {
    id: entry
    property string title: ""
    property string subtitle: ""
    property bool selected: false // the page shown
    property bool inForce: false  // what the keyboard shows now comes from this mode
    signal clicked
    width: 210
    height: column.implicitHeight + 16
    radius: 8
    color: entry.selected ? "#2e7d32" : (area.containsMouse ? "#3a3f47" : "#2a2d33")
    border.width: entry.inForce ? 2 : 0
    border.color: "#66bb6a"
    Column {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.margins: 10
        spacing: 2
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            color: "white"
            font.pixelSize: 14
            font.bold: true
            text: (entry.inForce ? "● " : "") + entry.title
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            color: "#c9ced6"
            font.pixelSize: 12
            text: entry.subtitle
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: entry.clicked()
    }
    Accessible.role: Accessible.Button
    Accessible.name: entry.title
}
