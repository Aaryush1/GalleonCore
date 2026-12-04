// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The keyboard effects the person has (`*.keys-fx`, docs/KEYS_FX.md): the list, the one that is played, the ones that come with the program to start from.
// QML presents and forwards: the files are read, checked and written in C++ (KeysFxStore, KeysFxLibrary), and nothing here reads a key press.
pragma ComponentBehavior: Bound
import QtQuick

Column {
    id: panel

    // KeysFxStore: effects, activeName, presetNames, use / stop / remove / addPreset / refresh.
    property var store: null
    // KeysFxEditor: the effect being edited (null in a test without it).
    property var editor: null
    // The file whose "Uninstall" was clicked once: the second click removes it.
    property string confirming: ""
    // The answer of a request: the error ("" when done) and the message to show when it was done.
    signal answered(string error, string done)

    spacing: 10
    width: parent ? parent.width : 400

    // The window was opened or came back: the folder may have changed (a file dropped in it).
    onVisibleChanged: if (panel.visible && panel.store !== null) panel.store.refresh()

    Text {
        color: "white"
        font.pixelSize: 15
        font.bold: true
        text: qsTr("Keyboard effects")
    }
    Text {
        width: parent.width
        wrapMode: Text.Wrap
        color: "#c9ced6"
        font.pixelSize: 13
        text: qsTr("An effect is a base colour that changes with time, and, if it has any, a glow or a ripple under the keys you press. The one you use replaces the base of the colours above, and its glow or ripple replaces the colour and the style chosen above. It only shows while the live lighting is on, and the keys only react when \"Keys glow under your fingers\" is on: an effect never switches that on, and it never learns which keys you press.")
    }
    Text {
        objectName: "keysFxActive"
        width: parent.width
        wrapMode: Text.Wrap
        color: "#9aa0a6"
        font.pixelSize: 13
        text: panel.store === null || panel.store.activeName === "" ? qsTr("No effect is in use: the colours above are shown.")
              : qsTr("In use: %1").arg(panel.store.activeName)
    }
    Column {
        objectName: "keysFxList"
        width: parent.width
        spacing: 6
        Repeater {
            model: panel.store !== null ? panel.store.effects : []
            Row {
                id: row
                required property var modelData
                objectName: "keysFxRow"
                spacing: 8
                Text {
                    objectName: "keysFxName"
                    width: 220
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    color: row.modelData.usable ? "white" : "#d9a0a0"
                    font.pixelSize: 14
                    text: (row.modelData.active ? "● " : "") + row.modelData.name
                    Accessible.name: text
                }
                Pill {
                    objectName: "keysFxUse"
                    visible: row.modelData.usable && !row.modelData.active
                    text: qsTr("Use")
                    onClicked: panel.answered(panel.store.use(row.modelData.file), qsTr("The keyboard effect %1 is in use.").arg(row.modelData.name))
                }
                Pill {
                    objectName: "keysFxStop"
                    visible: row.modelData.active
                    selected: true
                    text: qsTr("Stop")
                    onClicked: panel.answered(panel.store.stop(), qsTr("No keyboard effect is in use any more."))
                }
                Pill {
                    objectName: "keysFxEdit"
                    visible: row.modelData.usable && panel.editor !== null
                    text: qsTr("Edit")
                    onClicked: {
                        const why = panel.editor.open(row.modelData.file)
                        if (why !== "")
                            panel.answered(why, "")
                    }
                }
                Pill {
                    objectName: "keysFxUninstall"
                    danger: true
                    selected: panel.confirming === row.modelData.file
                    text: panel.confirming === row.modelData.file ? qsTr("Click again to uninstall") : qsTr("Uninstall")
                    onClicked: {
                        if (panel.confirming !== row.modelData.file) {
                            panel.confirming = row.modelData.file
                            return
                        }
                        panel.confirming = ""
                        if (panel.editor !== null && panel.editor.editing)
                            panel.editor.close()
                        panel.answered(panel.store.remove(row.modelData.file), qsTr("The keyboard effect %1 was uninstalled.").arg(row.modelData.name))
                    }
                }
                Text {
                    objectName: "keysFxWhy"
                    visible: !row.modelData.usable
                    anchors.verticalCenter: parent.verticalCenter
                    color: "#d9a0a0"
                    font.pixelSize: 12
                    text: qsTr("not usable: %1").arg(row.modelData.why)
                }
            }
        }
    }
    KeysFxEditorForm {
        objectName: "keysFxEditorForm"
        visible: panel.editor !== null && panel.editor.editing
        editor: panel.editor
        onAnswered: (error, done) => panel.answered(error, done)
    }
    Connections {
        target: panel.editor
        ignoreUnknownSignals: true
        function onSaved() { panel.store.refresh() }
    }
    Text {
        objectName: "keysFxEmpty"
        visible: panel.store !== null && panel.store.effects.length === 0
        width: parent.width
        wrapMode: Text.Wrap
        color: "#9aa0a6"
        font.pixelSize: 13
        text: qsTr("You have no effect yet. Add one of the effects below to start from.")
    }
    Text {
        color: "white"
        font.pixelSize: 14
        font.bold: true
        text: qsTr("Add an effect to start from")
    }
    Flow {
        objectName: "keysFxPresets"
        width: parent.width
        spacing: 8
        Repeater {
            model: panel.store !== null ? panel.store.presetNames : []
            Pill {
                required property string modelData
                required property int index
                objectName: "keysFxPreset" + index
                text: modelData
                onClicked: panel.answered(panel.store.addPreset(index), qsTr("The keyboard effect %1 was added to your list. Choose Use to play it.").arg(modelData))
            }
        }
    }
}
