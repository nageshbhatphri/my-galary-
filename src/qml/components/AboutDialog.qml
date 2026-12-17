import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dlg
    title: "About Folder Gallery"
    modal: true
    anchors.centerIn: parent
    standardButtons: Dialog.Ok

    property string appName: "Folder Gallery"
    property string appVersion: "0.1.0"

    ColumnLayout {
        spacing: 8
        Label {
            text: dlg.appName
            font.pixelSize: 18
            font.bold: true
        }
        Label {
            text: "Version: " + dlg.appVersion
        }
        Label {
            text: "Modern C++20 / Qt 6 Media Gallery"
            opacity: 0.7
        }
    }
}
