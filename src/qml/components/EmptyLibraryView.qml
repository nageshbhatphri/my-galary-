import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: emptyRoot
    property color accentColor: "#1B4B9C"
    property color cardColor: "#FFFFFF"
    property color textPrimary: "#12161F"
    property color textSecondary: "#5D6677"

    signal addFirstFolderClicked()

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 440)
        height: 260
        radius: 28
        color: emptyRoot.cardColor

        ColumnLayout {
            anchors.centerIn: parent
            spacing: 14
            width: parent.width - 48

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: "Add your first folder"
                font.pixelSize: 24
                font.bold: true
                color: emptyRoot.textPrimary
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: "Folder Gallery only shows media from folders you explicitly add. Your files on disk are never modified."
                color: emptyRoot.textSecondary
                font.pixelSize: 14
            }
            Button {
                Layout.alignment: Qt.AlignHCenter
                text: "Choose Folder"
                highlighted: true
                onClicked: emptyRoot.addFirstFolderClicked()
            }
        }
    }
}
