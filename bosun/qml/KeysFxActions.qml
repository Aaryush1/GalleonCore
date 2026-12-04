// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// What can be done with the effect being edited: save it over its file, save it as a copy, or leave it. A draft that breaks a rule says why and cannot be saved.
import QtQuick

Column {
    id: actions

    property var editor: null // KeysFxEditor
    // The answer of a request: the error ("" when done) and the message to show when it was done.
    signal answered(string error, string done)

    spacing: 10

    Text {
        objectName: "keysFxEditProblem"
        visible: actions.editor !== null && actions.editor.problem !== ""
        width: parent.width
        wrapMode: Text.Wrap
        color: "#d9a0a0"
        font.pixelSize: 13
        text: actions.editor !== null ? actions.editor.problem : ""
    }
    Row {
        spacing: 8
        Pill {
            objectName: "keysFxEditSave"
            enabledLook: actions.editor !== null && actions.editor.dirty && actions.editor.problem === ""
            text: qsTr("Save")
            onClicked: actions.answered(actions.editor.save(), qsTr("The keyboard effect was saved."))
        }
        Pill {
            objectName: "keysFxEditSaveCopy"
            enabledLook: actions.editor !== null && actions.editor.problem === ""
            text: qsTr("Save as a copy")
            onClicked: actions.answered(actions.editor.saveAsCopy(), qsTr("The keyboard effect was saved as a copy."))
        }
        Pill {
            objectName: "keysFxEditClose"
            text: actions.editor !== null && actions.editor.dirty ? qsTr("Cancel") : qsTr("Close")
            onClicked: actions.editor.close()
        }
    }
}
