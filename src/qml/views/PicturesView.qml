import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia

Item {
    id: picRoot
    property color cardColor: "#FFFFFF"
    property color surfaceAlt: "#E4EAF3"
    property color accentColor: "#1B4B9C"
    property color textPrimary: "#12161F"
    property color textSecondary: "#5D6677"

    signal openPhoto(int rowIndex)
    signal openVideo(int rowIndex)

    property int hoveredVideoRow: -1
    property string hoveredVideoUrl: ""

    // Single bounded muted preview player for hovered video tiles
    MediaPlayer {
        id: hoverPreviewPlayer
        source: picRoot.hoveredVideoUrl
        loops: MediaPlayer.Infinite
        audioOutput: AudioOutput { muted: true; volume: 0.0 }
        videoOutput: hoverVideoOut
        onSourceChanged: {
            if (picRoot.hoveredVideoUrl !== "") play();
            else stop();
        }
    }

    VideoOutput {
        id: hoverVideoOut
        visible: false
    }

    GridView {
        id: grid
        anchors.fill: parent
        clip: true
        cacheBuffer: 1200
        readonly property int tileBase: Settings.thumbnailSize
        readonly property int cols: Math.max(2, Math.floor(width / tileBase))
        cellWidth: width / cols
        cellHeight: cellWidth
        model: Library.galleryModel

        // Ctrl + mouse wheel changes tile size smoothly
        WheelHandler {
            acceptedModifiers: Qt.ControlModifier
            onWheel: (event) => {
                Settings.adjustThumbnailSize(event.angleDelta.y > 0 ? 16 : -16);
                event.accepted = true;
            }
        }

        delegate: Item {
            id: tileDelegate
            width: grid.cellWidth
            height: grid.cellHeight

            Rectangle {
                anchors.fill: parent
                anchors.margins: 2
                radius: 8
                color: picRoot.surfaceAlt
                clip: true

                Image {
                    id: thumbImg
                    anchors.fill: parent
                    source: decodeFailed ? "" : thumbUrl
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    cache: true
                    visible: !decodeFailed && status === Image.Ready
                }

                // Hovered muted video preview
                Item {
                    anchors.fill: parent
                    visible: mediaType === 2 && picRoot.hoveredVideoRow === index && hoverPreviewPlayer.playbackState === MediaPlayer.PlayingState
                    ShaderEffectSource {
                        anchors.fill: parent
                        sourceItem: hoverVideoOut
                        live: true
                    }
                }

                // Corrupt or unsupported placeholder (never crashes)
                ColumnLayout {
                    anchors.centerIn: parent
                    width: parent.width - 16
                    visible: decodeFailed || thumbImg.status === Image.Error
                    spacing: 6
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: ext.toUpperCase()
                        font.bold: true
                        font.pixelSize: 12
                        color: picRoot.accentColor
                    }
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: name
                        elide: Text.ElideMiddle
                        font.pixelSize: 11
                        color: picRoot.textPrimary
                    }
                    Button {
                        Layout.alignment: Qt.AlignHCenter
                        text: "Open default"
                        font.pixelSize: 10
                        onClicked: MediaActions.openWithDefaultApp(path)
                    }
                }

                // Date group chip on first items or date transitions
                Rectangle {
                    visible: index === 0 || (Library.galleryModel.get(index - 1).dateGroupLabel !== dateGroupLabel)
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.margins: 6
                    radius: 10
                    color: "#B012161F"
                    implicitWidth: dateLbl.implicitWidth + 12
                    implicitHeight: dateLbl.implicitHeight + 6
                    Label {
                        id: dateLbl
                        anchors.centerIn: parent
                        text: locationName !== "" ? (dateGroupLabel + " · " + locationName) : dateGroupLabel
                        color: "#FFFFFF"
                        font.pixelSize: 10
                        font.bold: true
                    }
                }

                // Favourite heart badge
                Rectangle {
                    visible: favourite
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: 6
                    width: 24
                    height: 24
                    radius: 12
                    color: "#99000000"
                    Label {
                        anchors.centerIn: parent
                        text: "♥"
                        color: "#FF5A79"
                        font.pixelSize: 13
                    }
                }

                // Burst group count badge
                Rectangle {
                    visible: burstGroupId > 0
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.margins: 6
                    radius: 8
                    color: "#B0000000"
                    implicitWidth: burstLbl.implicitWidth + 10
                    implicitHeight: 20
                    Label {
                        id: burstLbl
                        anchors.centerIn: parent
                        text: "Burst"
                        color: "#FFFFFF"
                        font.pixelSize: 10
                    }
                }

                // Video play icon + duration badge
                Rectangle {
                    visible: mediaType === 2
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right
                    anchors.margins: 6
                    radius: 10
                    color: "#B0000000"
                    implicitWidth: vidRow.implicitWidth + 12
                    implicitHeight: 22
                    RowLayout {
                        id: vidRow
                        anchors.centerIn: parent
                        spacing: 4
                        Label { text: "▶"; color: "#FFFFFF"; font.pixelSize: 10 }
                        Label { text: durationText !== "" ? durationText : "VIDEO"; color: "#FFFFFF"; font.pixelSize: 10; font.bold: true }
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    onEntered: {
                        if (mediaType === 2 && !decodeFailed) {
                            picRoot.hoveredVideoRow = index;
                            picRoot.hoveredVideoUrl = fileUrl;
                        }
                    }
                    onExited: {
                        if (picRoot.hoveredVideoRow === index) {
                            picRoot.hoveredVideoRow = -1;
                            picRoot.hoveredVideoUrl = "";
                        }
                    }
                    onClicked: {
                        if (decodeFailed) {
                            MediaActions.openWithDefaultApp(path);
                        } else if (mediaType === 2) {
                            picRoot.hoveredVideoRow = -1;
                            picRoot.hoveredVideoUrl = "";
                            picRoot.openVideo(index);
                        } else {
                            picRoot.openPhoto(index);
                        }
                    }
                }
            }
        }
    }
}
