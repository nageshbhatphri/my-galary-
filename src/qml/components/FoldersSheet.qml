import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: sheet
    title: "Library Folders"
    modal: true
    width: 680
    height: 480
    anchors.centerIn: parent

    property color cardColor: "#FFFFFF"
    property color textPrimary: "#12161F"
    property color textSecondary: "#5D6677"
    property color accentColor: "#1B4B9C"

    signal requestAddFolder()

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Button {
                text: "+ Add Folder"
                highlighted: true
                onClicked: sheet.requestAddFolder()
            }
            Button {
                text: "Refresh Status"
                onClicked: Library.refreshFolderStatuses()
            }
            Item { Layout.fillWidth: true }
            Button {
                visible: Library.canUndoRemove
                text: "Undo Remove"
                onClicked: Library.undoLastRemoveFolder()
            }
        }

        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 8
            model: Library.foldersModel

            delegate: Rectangle {
                width: ListView.view.width
                height: 92
                radius: 14
                color: sheet.cardColor

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            text: name + " (" + itemCount + ")"
                            font.bold: true
                            color: sheet.textPrimary
                        }
                        Label {
                            text: "[" + statusText + "]"
                            color: statusCode === 0 ? sheet.accentColor : "#D9534F"
                            font.pixelSize: 12
                        }
                        Item { Layout.fillWidth: true }
                        Label {
                            text: "Last scan: " + lastScanText
                            color: sheet.textSecondary
                            font.pixelSize: 11
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: path
                        elide: Text.ElideMiddle
                        color: sheet.textSecondary
                        font.pixelSize: 12
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        CheckBox {
                            text: "Include sub-folders"
                            checked: includeSubfolders
                            onToggled: Library.setIncludeSubfolders(folderId, checked)
                        }
                        CheckBox {
                            text: "Enabled"
                            checked: enabled
                            onToggled: Library.setFolderEnabled(folderId, checked)
                        }
                        Item { Layout.fillWidth: true }
                        Button {
                            text: "Rescan"
                            onClicked: Library.rescanFolder(folderId)
                        }
                        Button {
                            text: "Remove"
                            onClicked: Library.removeFolder(folderId)
                        }
                    }
                }
            }
        }
    }
}
