import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: pvRoot
    color: "#000000"
    visible: false
    focus: visible

    property int currentIndex: -1
    property var currentItem: ({})
    property var exifInfo: ({})
    property real zoomScale: 1.0
    property real panX: 0
    property real panY: 0
    property int viewRotation: 0
    property bool slideshowRunning: false
    property bool infoOpen: false
    property bool fullscreenActive: false

    signal closeRequested()
    signal toggleFullscreenRequested(bool fs)

    function openAt(rowIndex) {
        if (rowIndex < 0 || rowIndex >= Library.galleryModel.totalCount) return;
        currentIndex = rowIndex;
        currentItem = Library.galleryModel.get(rowIndex);
        zoomScale = 1.0;
        panX = 0;
        panY = 0;
        viewRotation = 0;
        exifInfo = MediaActions.inspectExif(currentItem.mediaId);
        visible = true;
        forceActiveFocus();
    }

    function step(delta) {
        const total = Library.galleryModel.totalCount;
        if (total <= 0) return;
        let next = (currentIndex + delta + total) % total;
        openAt(next);
    }

    function closeViewer() {
        slideshowRunning = false;
        if (fullscreenActive) {
            fullscreenActive = false;
            toggleFullscreenRequested(false);
        }
        visible = false;
        closeRequested();
    }

    Timer {
        interval: 3500
        running: pvRoot.visible && pvRoot.slideshowRunning
        repeat: true
        onTriggered: pvRoot.step(1)
    }

    Keys.onLeftPressed: step(-1)
    Keys.onRightPressed: step(1)
    Keys.onEscapePressed: closeViewer()
    Keys.onPressed: (ev) => {
        if (ev.key === Qt.Key_F) {
            fullscreenActive = !fullscreenActive;
            toggleFullscreenRequested(fullscreenActive);
            ev.accepted = true;
        } else if (ev.key === Qt.Key_Plus || ev.key === Qt.Key_Equal) {
            zoomScale = Math.min(8.0, zoomScale * 1.25);
            ev.accepted = true;
        } else if (ev.key === Qt.Key_Minus) {
            zoomScale = Math.max(1.0, zoomScale / 1.25);
            if (zoomScale <= 1.0) { panX = 0; panY = 0; }
            ev.accepted = true;
        } else if (ev.key === Qt.Key_0) {
            zoomScale = 1.0; panX = 0; panY = 0;
            ev.accepted = true;
        }
    }

    // Main image canvas with zoom & pan
    Item {
        id: stage
        anchors.fill: parent
        clip: true

        Image {
            id: fullImg
            anchors.centerIn: parent
            width: stage.width
            height: stage.height
            source: pvRoot.visible && pvRoot.currentItem.fileUrl ? pvRoot.currentItem.fileUrl : ""
            fillMode: Image.PreserveAspectFit
            autoTransform: true
            asynchronous: true
            rotation: pvRoot.viewRotation
            scale: pvRoot.zoomScale
            transform: Translate { x: pvRoot.panX; y: pvRoot.panY }
        }

        ColumnLayout {
            anchors.centerIn: parent
            visible: fullImg.status === Image.Error
            spacing: 10
            Label {
                Layout.alignment: Qt.AlignHCenter
                text: pvRoot.currentItem.name || "Cannot display file"
                color: "#FFFFFF"
                font.pixelSize: 16
            }
            Button {
                Layout.alignment: Qt.AlignHCenter
                text: "Open with default app"
                onClicked: MediaActions.openWithDefaultApp(pvRoot.currentItem.path)
            }
        }

        WheelHandler {
            onWheel: (ev) => {
                const factor = ev.angleDelta.y > 0 ? 1.15 : (1.0 / 1.15);
                pvRoot.zoomScale = Math.max(1.0, Math.min(8.0, pvRoot.zoomScale * factor));
                if (pvRoot.zoomScale <= 1.0) {
                    pvRoot.panX = 0;
                    pvRoot.panY = 0;
                }
            }
        }

        DragHandler {
            enabled: pvRoot.zoomScale > 1.0
            onTranslationChanged: (delta) => {
                pvRoot.panX += delta.x;
                pvRoot.panY += delta.y;
            }
        }

        TapHandler {
            onDoubleTapped: {
                if (pvRoot.zoomScale > 1.05) {
                    pvRoot.zoomScale = 1.0; pvRoot.panX = 0; pvRoot.panY = 0;
                } else {
                    pvRoot.zoomScale = 2.2;
                }
            }
        }
    }

    // Top bar
    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 56
        color: "#AA000000"

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 8

            Button { text: "← Back"; onClicked: pvRoot.closeViewer() }
            Label {
                Layout.fillWidth: true
                text: pvRoot.currentItem.name || ""
                color: "#FFFFFF"
                elide: Text.ElideMiddle
                font.bold: true
            }
            Button {
                text: pvRoot.currentItem.favourite ? "♥" : "♡"
                onClicked: {
                    MediaActions.toggleFavourite(pvRoot.currentItem.mediaId);
                    pvRoot.currentItem = Library.galleryModel.get(pvRoot.currentIndex);
                }
            }
            Button {
                text: "↻ Rotate"
                onClicked: pvRoot.viewRotation = (pvRoot.viewRotation + 90) % 360
            }
            Button {
                text: pvRoot.slideshowRunning ? "⏸ Slideshow" : "▶ Slideshow"
                onClicked: pvRoot.slideshowRunning = !pvRoot.slideshowRunning
            }
            Button {
                text: pvRoot.fullscreenActive ? "Exit Full" : "Fullscreen"
                onClicked: {
                    pvRoot.fullscreenActive = !pvRoot.fullscreenActive;
                    pvRoot.toggleFullscreenRequested(pvRoot.fullscreenActive);
                }
            }
            Button {
                text: "Info"
                onClicked: pvRoot.infoOpen = !pvRoot.infoOpen
            }
        }
    }

    // Left / Right navigation buttons
    Button {
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        anchors.margins: 16
        text: "‹"
        font.pixelSize: 24
        onClicked: pvRoot.step(-1)
    }
    Button {
        anchors.right: pvRoot.infoOpen ? infoDrawer.left : parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.margins: 16
        text: "›"
        font.pixelSize: 24
        onClicked: pvRoot.step(1)
    }

    // EXIF Info panel
    Rectangle {
        id: infoDrawer
        visible: pvRoot.infoOpen
        anchors.top: parent.top
        anchors.topMargin: 56
        anchors.bottom: filmstripBar.top
        anchors.right: parent.right
        width: 300
        color: "#E6141820"

        ScrollView {
            anchors.fill: parent
            anchors.margins: 14
            contentWidth: availableWidth
            ColumnLayout {
                width: availableWidth
                spacing: 8
                Label { text: "File & EXIF Details"; color: "#FFFFFF"; font.bold: true; font.pixelSize: 15 }
                Label { text: "Path: " + (pvRoot.exifInfo.path || ""); color: "#CBD3E1"; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true; font.pixelSize: 12 }
                Label { text: "Resolution: " + (pvRoot.exifInfo.width || 0) + " × " + (pvRoot.exifInfo.height || 0); color: "#CBD3E1"; font.pixelSize: 12 }
                Label { text: "Size: " + ((pvRoot.exifInfo.sizeBytes || 0) / 1024).toFixed(1) + " KB"; color: "#CBD3E1"; font.pixelSize: 12 }
                Label { text: "Date: " + (pvRoot.exifInfo.dateText || ""); color: "#CBD3E1"; font.pixelSize: 12 }
                Label { visible: (pvRoot.exifInfo.cameraModel || "") !== ""; text: "Camera: " + (pvRoot.exifInfo.cameraMake || "") + " " + (pvRoot.exifInfo.cameraModel || ""); color: "#CBD3E1"; wrapMode: Text.WordWrap; Layout.fillWidth: true; font.pixelSize: 12 }
                Label { visible: (pvRoot.exifInfo.iso || 0) > 0; text: "ISO " + pvRoot.exifInfo.iso + "  f/" + (pvRoot.exifInfo.aperture || 0).toFixed(1) + "  " + (pvRoot.exifInfo.focalLength || 0).toFixed(0) + "mm"; color: "#CBD3E1"; font.pixelSize: 12 }
                Label { visible: (pvRoot.exifInfo.gps || "") !== ""; text: "GPS: " + (pvRoot.exifInfo.gps || ""); color: "#CBD3E1"; font.pixelSize: 12 }
                Button {
                    text: "Open in Explorer"
                    onClicked: MediaActions.openInExplorer(pvRoot.currentItem.path)
                }
            }
        }
    }

    // Bottom Filmstrip
    Rectangle {
        id: filmstripBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 76
        color: "#AA000000"

        ListView {
            id: filmstrip
            anchors.fill: parent
            anchors.margins: 8
            orientation: ListView.Horizontal
            spacing: 6
            clip: true
            model: Library.galleryModel
            currentIndex: pvRoot.currentIndex

            delegate: Rectangle {
                width: 58
                height: 58
                radius: 8
                border.width: index === pvRoot.currentIndex ? 2 : 0
                border.color: "#5C8AFF"
                color: "#20242E"
                clip: true

                Image {
                    anchors.fill: parent
                    anchors.margins: 2
                    source: thumbUrl
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: pvRoot.openAt(index)
                }
            }
        }
    }
}
