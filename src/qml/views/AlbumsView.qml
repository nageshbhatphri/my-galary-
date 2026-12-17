import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: albumsRoot
    property color cardColor: "#FFFFFF"
    property color surfaceAlt: "#E4EAF3"
    property color accentColor: "#1B4B9C"
    property color textPrimary: "#12161F"
    property color textSecondary: "#5D6677"

    spacing: 12

    // Breadcrumb navigation + View All
    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        Repeater {
            model: Library.albumsModel.breadcrumbs
            delegate: RowLayout {
                spacing: 6
                Button {
                    flat: true
                    text: modelData.title
                    font.bold: index === Library.albumsModel.breadcrumbs.length - 1
                    onClicked: Library.albumsModel.navigateToBreadcrumb(index)
                }
                Label {
                    visible: index < Library.albumsModel.breadcrumbs.length - 1
                    text: "›"
                    color: albumsRoot.textSecondary
                }
            }
        }

        Item { Layout.fillWidth: true }

        Button {
            text: "View all"
            onClicked: {
                Library.clearGalleryFilter();
                Library.navigateToPicturesRequested();
            }
        }
    }

    GridView {
        id: albumGrid
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        readonly property int cols: Math.max(2, Math.floor(width / 220))
        cellWidth: width / cols
        cellHeight: cellWidth * 1.12
        model: Library.albumsModel

        delegate: Item {
            width: albumGrid.cellWidth
            height: albumGrid.cellHeight

            Rectangle {
                anchors.fill: parent
                anchors.margins: 8
                radius: 22
                color: albumsRoot.cardColor

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 16
                        color: albumsRoot.surfaceAlt
                        clip: true

                        Image {
                            anchors.fill: parent
                            source: coverThumbUrl
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            visible: coverThumbUrl !== ""
                        }

                        Label {
                            anchors.centerIn: parent
                            visible: coverThumbUrl === ""
                            text: isSystem ? (albumId === "sys:favourites" ? "♥" : "◷") : "📁"
                            font.pixelSize: 32
                            color: albumsRoot.accentColor
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: title
                            font.bold: true
                            font.pixelSize: 14
                            elide: Text.ElideRight
                            color: albumsRoot.textPrimary
                        }
                        Label {
                            text: itemCount
                            font.pixelSize: 12
                            color: albumsRoot.textSecondary
                        }
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        if (!isSystem && hasSubfolders) {
                            Library.albumsModel.openNestedFolder(title, path);
                        } else {
                            Library.openAlbumItems(albumId, title, path, folderId, isSystem);
                        }
                    }
                }
            }
        }
    }
}
