import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: colRoot
    property color cardColor: "#FFFFFF"
    property color accentColor: "#1B4B9C"
    property color textPrimary: "#12161F"
    property color textSecondary: "#5D6677"

    contentWidth: availableWidth

    readonly property var items: [
        { key: "videos", title: "Videos", subtitle: "All indexed video clips", count: Library.collectionCounts.videos || 0, icon: "▶" },
        { key: "screenshots", title: "Screenshots", subtitle: "Captured screens & windows", count: Library.collectionCounts.screenshots || 0, icon: "▣" },
        { key: "documents", title: "Documents", subtitle: "Scanned docs & receipts", count: Library.collectionCounts.documents || 0, icon: "▤" },
        { key: "locations", title: "Locations", subtitle: "Photos with EXIF GPS tags", count: Library.collectionCounts.locations || 0, icon: "◎" },
        { key: "music", title: "Music", subtitle: "Audio tracks (separate from Pictures)", count: Library.collectionCounts.music || 0, icon: "♫" }
    ]

    GridLayout {
        width: colRoot.availableWidth
        columns: width > 720 ? 3 : 2
        columnSpacing: 14
        rowSpacing: 14

        Repeater {
            model: colRoot.items
            delegate: Rectangle {
                Layout.fillWidth: true
                height: 120
                radius: 22
                color: colRoot.cardColor

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 14

                    Rectangle {
                        width: 52
                        height: 52
                        radius: 16
                        color: Qt.alpha(colRoot.accentColor, 0.12)
                        Label {
                            anchors.centerIn: parent
                            text: modelData.icon
                            font.pixelSize: 22
                            color: colRoot.accentColor
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            text: modelData.title
                            font.bold: true
                            font.pixelSize: 16
                            color: colRoot.textPrimary
                        }
                        Label {
                            text: modelData.subtitle
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                            color: colRoot.textSecondary
                        }
                    }

                    Label {
                        text: modelData.count
                        font.bold: true
                        font.pixelSize: 18
                        color: colRoot.accentColor
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: Library.openCollection(modelData.key)
                }
            }
        }
    }
}
