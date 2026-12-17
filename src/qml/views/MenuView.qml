import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: menuRoot
    property color cardColor: "#FFFFFF"
    property color accentColor: "#1B4B9C"
    property color textPrimary: "#12161F"
    property color textSecondary: "#5D6677"

    signal openSettingsRequested()
    signal openFoldersRequested()

    contentWidth: availableWidth

    ColumnLayout {
        width: Math.min(menuRoot.availableWidth, 720)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 12

        GridLayout {
            Layout.fillWidth: true
            columns: width > 540 ? 2 : 1
            columnSpacing: 12
            rowSpacing: 12

            Repeater {
                model: [
                    { key: "videos", label: "Videos", sub: (Library.collectionCounts.videos || 0) + " items" },
                    { key: "favourites", label: "Favourites", sub: (Library.collectionCounts.favourites || 0) + " items" },
                    { key: "recent", label: "Recent", sub: (Library.collectionCounts.recent || 0) + " items" },
                    { key: "locked", label: "Private / Locked", sub: "AES / XChaCha20 encrypted vault (Phase 8)" },
                    { key: "trash", label: "Recycle bin", sub: "30-day recoverable trash (Phase 5)" },
                    { key: "removed", label: "Show removed folders", sub: "Restore hidden folders (Phase 8)" },
                    { key: "folders", label: "Library Folders", sub: Library.foldersModel.count + " active directory(ies)" },
                    { key: "settings", label: "Settings", sub: "Theme, thumbnails, cache, About v" + AppInfo.version }
                ]

                delegate: Rectangle {
                    Layout.fillWidth: true
                    height: 76
                    radius: 20
                    color: menuRoot.cardColor

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 2
                        Label {
                            text: modelData.label
                            font.bold: true
                            font.pixelSize: 15
                            color: menuRoot.textPrimary
                        }
                        Label {
                            text: modelData.sub
                            font.pixelSize: 12
                            color: menuRoot.textSecondary
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            if (modelData.key === "settings") menuRoot.openSettingsRequested();
                            else if (modelData.key === "folders") menuRoot.openFoldersRequested();
                            else if (modelData.key === "videos" || modelData.key === "favourites" || modelData.key === "recent") {
                                Library.openCollection(modelData.key);
                            }
                        }
                    }
                }
            }
        }
    }
}
