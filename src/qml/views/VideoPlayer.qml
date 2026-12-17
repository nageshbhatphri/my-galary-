import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtMultimedia

Rectangle {
    id: vpRoot
    color: "#000000"
    visible: false
    focus: visible

    property int currentIndex: -1
    property var currentItem: ({})
    property bool controlsVisible: true
    property bool fullscreenActive: false
    property bool miniOnTop: false
    property bool shuffleOn: false
    property int repeatMode: 0 // 0=Off, 1=All, 2=One
    property int videoRotation: 0
    property int fitMode: VideoOutput.PreserveAspectFit
    property real playbackRate: 1.0
    property real hoverSeekRatio: 0.0
    property bool hoverPreviewActive: false
    property string externalSubtitlePath: ""

    signal closeRequested()
    signal toggleFullscreenRequested(bool fs)
    signal toggleAlwaysOnTopRequested(bool onTop)

    function formatMs(ms) {
        if (!ms || ms < 0) return "0:00";
        const s = Math.floor(ms / 1000);
        const h = Math.floor(s / 3600);
        const m = Math.floor((s % 3600) / 60);
        const sec = s % 60;
        const pad = (n) => (n < 10 ? "0" + n : "" + n);
        return h > 0 ? (h + ":" + pad(m) + ":" + pad(sec)) : (m + ":" + pad(sec));
    }

    function openAt(rowIndex) {
        if (rowIndex < 0 || rowIndex >= Library.galleryModel.totalCount) return;
        currentIndex = rowIndex;
        currentItem = Library.galleryModel.get(rowIndex);
        videoRotation = 0;
        playbackRate = 1.0;
        externalSubtitlePath = "";
        visible = true;
        controlsVisible = true;
        hideTimer.restart();
        forceActiveFocus();

        player.source = currentItem.fileUrl;
        player.playbackRate = 1.0;
        player.play();
        if (currentItem.resumePosMs > 1500) {
            resumeSeekTimer.targetPos = currentItem.resumePosMs;
            resumeSeekTimer.restart();
        }
    }

    function closePlayer() {
        if (currentItem && currentItem.mediaId && player.position > 0) {
            MediaActions.saveResumePosition(currentItem.mediaId, player.position);
        }
        player.stop();
        if (fullscreenActive) {
            fullscreenActive = false;
            toggleFullscreenRequested(false);
        }
        if (miniOnTop) {
            miniOnTop = false;
            toggleAlwaysOnTopRequested(false);
        }
        visible = false;
        closeRequested();
    }

    function stepVideo(delta) {
        const total = Library.galleryModel.totalCount;
        if (total <= 0) return;
        if (shuffleOn && total > 1) {
            openAt(Math.floor(Math.random() * total));
            return;
        }
        for (let i = 1; i <= total; ++i) {
            const idx = (currentIndex + delta * i + total) % total;
            const cand = Library.galleryModel.get(idx);
            if (cand.mediaType === 2) {
                openAt(idx);
                return;
            }
        }
    }

    function showControls() {
        controlsVisible = true;
        hideTimer.restart();
    }

    Timer {
        id: hideTimer
        interval: 3000
        onTriggered: {
            if (vpRoot.visible && player.playbackState === MediaPlayer.PlayingState && !moreMenu.visible && !subMenu.visible) {
                vpRoot.controlsVisible = false;
            }
        }
    }

    Timer {
        id: resumeSeekTimer
        property int targetPos: 0
        interval: 150
        onTriggered: player.position = targetPos
    }

    FileDialog {
        id: subFileDialog
        title: "Load Subtitle (.srt / .vtt)"
        nameFilters: ["Subtitles (*.srt *.vtt)", "All files (*)"]
        onAccepted: vpRoot.externalSubtitlePath = selectedFile.toString()
    }

    MediaPlayer {
        id: player
        audioOutput: AudioOutput {
            id: audioOut
            volume: Settings.videoVolume
            muted: Settings.videoMuted
        }
        videoOutput: videoOut
        onMediaStatusChanged: {
            if (mediaStatus === MediaPlayer.EndOfMedia) {
                if (vpRoot.repeatMode === 2) {
                    player.position = 0;
                    player.play();
                } else if (vpRoot.repeatMode === 1 || vpRoot.shuffleOn) {
                    vpRoot.stepVideo(1);
                }
            }
        }
    }

    Keys.onPressed: (ev) => {
        vpRoot.showControls();
        if (ev.key === Qt.Key_Space) {
            player.playbackState === MediaPlayer.PlayingState ? player.pause() : player.play();
            ev.accepted = true;
        } else if (ev.key === Qt.Key_Left) {
            player.position = Math.max(0, player.position - 10000);
            ev.accepted = true;
        } else if (ev.key === Qt.Key_Right) {
            player.position = Math.min(player.duration, player.position + 10000);
            ev.accepted = true;
        } else if (ev.key === Qt.Key_Up) {
            Settings.videoVolume = Math.min(1.0, Settings.videoVolume + 0.05);
            ev.accepted = true;
        } else if (ev.key === Qt.Key_Down) {
            Settings.videoVolume = Math.max(0.0, Settings.videoVolume - 0.05);
            ev.accepted = true;
        } else if (ev.key === Qt.Key_F) {
            vpRoot.fullscreenActive = !vpRoot.fullscreenActive;
            vpRoot.toggleFullscreenRequested(vpRoot.fullscreenActive);
            ev.accepted = true;
        } else if (ev.key === Qt.Key_M) {
            Settings.videoMuted = !Settings.videoMuted;
            ev.accepted = true;
        } else if (ev.key === Qt.Key_N) {
            vpRoot.stepVideo(1);
            ev.accepted = true;
        } else if (ev.key === Qt.Key_P) {
            vpRoot.stepVideo(-1);
            ev.accepted = true;
        } else if (ev.key === Qt.Key_Escape) {
            if (vpRoot.fullscreenActive) {
                vpRoot.fullscreenActive = false;
                vpRoot.toggleFullscreenRequested(false);
            } else {
                vpRoot.closePlayer();
            }
            ev.accepted = true;
        }
    }

    VideoOutput {
        id: videoOut
        anchors.fill: parent
        fillMode: vpRoot.fitMode
        orientation: vpRoot.videoRotation
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: vpRoot.controlsVisible ? Qt.ArrowCursor : Qt.BlankCursor
        onPositionChanged: vpRoot.showControls()
        onClicked: vpRoot.showControls()
        onDoubleClicked: {
            vpRoot.fullscreenActive = !vpRoot.fullscreenActive;
            vpRoot.toggleFullscreenRequested(vpRoot.fullscreenActive);
        }
    }

    // Top Bar (Home / back + app name)
    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 58
        visible: vpRoot.controlsVisible
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#CC000000" }
            GradientStop { position: 1.0; color: "#00000000" }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 12

            Button {
                text: "← Home"
                onClicked: vpRoot.closePlayer()
            }
            Label {
                text: AppInfo.appName
                color: "#FFFFFF"
                font.pixelSize: 16
                font.bold: true
            }
            Item { Layout.fillWidth: true }
        }
    }

    // Bottom Controls Bar
    Rectangle {
        id: bottomBar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 126
        visible: vpRoot.controlsVisible
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#00000000" }
            GradientStop { position: 0.4; color: "#B8000000" }
            GradientStop { position: 1.0; color: "#EB000000" }
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: 18
            anchors.rightMargin: 18
            anchors.bottomMargin: 12
            spacing: 6

            // Hover seekbar thumbnail preview popup
            Rectangle {
                visible: vpRoot.hoverPreviewActive && vpRoot.currentItem.path !== undefined
                width: 152
                height: 102
                radius: 10
                color: "#11151E"
                border.color: "#4F83FF"
                x: Math.max(0, Math.min(parent.width - width, vpRoot.hoverSeekRatio * parent.width - width / 2))

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 4
                    spacing: 2
                    Image {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        source: vpRoot.hoverPreviewActive && vpRoot.currentItem.path
                            ? ("image://fgthumb/frame?path=" + encodeURIComponent(vpRoot.currentItem.path) + "&ms=" + Math.floor(vpRoot.hoverSeekRatio * player.duration))
                            : ""
                    }
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: vpRoot.formatMs(vpRoot.hoverSeekRatio * player.duration)
                        color: "#FFFFFF"
                        font.pixelSize: 10
                    }
                }
            }

            // Seek bar with current and total time
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Label { text: vpRoot.formatMs(player.position); color: "#FFFFFF"; font.pixelSize: 12 }
                Slider {
                    id: seekSlider
                    Layout.fillWidth: true
                    from: 0
                    to: Math.max(1, player.duration)
                    value: player.position
                    onMoved: player.position = value

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.NoButton
                        hoverEnabled: true
                        onEntered: vpRoot.hoverPreviewActive = true
                        onExited: vpRoot.hoverPreviewActive = false
                        onPositionChanged: (m) => {
                            vpRoot.hoverSeekRatio = Math.max(0, Math.min(1, m.x / width));
                            vpRoot.showControls();
                        }
                    }
                }
                Label { text: vpRoot.formatMs(player.duration); color: "#CCCCCC"; font.pixelSize: 12 }
            }

            // Controls Row: File name left | Center transport | Right utilities
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    Layout.preferredWidth: 200
                    text: vpRoot.currentItem.name || ""
                    color: "#FFFFFF"
                    elide: Text.ElideMiddle
                    font.pixelSize: 13
                }

                Item { Layout.fillWidth: true }

                // Centre controls: Shuffle, Prev, -10s, Gradient-ring Play/Pause, +30s, Next, Repeat
                Button {
                    flat: true
                    text: vpRoot.shuffleOn ? "🔀*" : "🔀"
                    onClicked: vpRoot.shuffleOn = !vpRoot.shuffleOn
                }
                Button {
                    flat: true
                    text: "⏮"
                    onClicked: vpRoot.stepVideo(-1)
                }
                Button {
                    flat: true
                    text: "↺10"
                    onClicked: player.position = Math.max(0, player.position - 10000)
                }

                // Large round gradient-ring Play/Pause button
                Rectangle {
                    width: 54
                    height: 54
                    radius: 27
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "#4D88FF" }
                        GradientStop { position: 1.0; color: "#8A5CFF" }
                    }
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 3
                        radius: 24
                        color: "#141822"
                        Label {
                            anchors.centerIn: parent
                            text: player.playbackState === MediaPlayer.PlayingState ? "⏸" : "▶"
                            color: "#FFFFFF"
                            font.pixelSize: 20
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: player.playbackState === MediaPlayer.PlayingState ? player.pause() : player.play()
                    }
                }

                Button {
                    flat: true
                    text: "30↻"
                    onClicked: player.position = Math.min(player.duration, player.position + 30000)
                }
                Button {
                    flat: true
                    text: "⏭"
                    onClicked: vpRoot.stepVideo(1)
                }
                Button {
                    flat: true
                    text: vpRoot.repeatMode === 2 ? "🔂1" : (vpRoot.repeatMode === 1 ? "🔁All" : "🔁")
                    onClicked: vpRoot.repeatMode = (vpRoot.repeatMode + 1) % 3
                }

                Item { Layout.fillWidth: true }

                // Right controls: Subtitles, Volume/Mute, Fullscreen, Always-on-top Mini, "..." menu
                Button {
                    flat: true
                    text: "CC"
                    onClicked: subMenu.open()
                    Menu {
                        id: subMenu
                        MenuItem { text: "Load .srt / .vtt file..."; onTriggered: subFileDialog.open() }
                        MenuItem {
                            text: "Disable subtitles"
                            onTriggered: {
                                player.activeSubtitleTrack = -1;
                                vpRoot.externalSubtitlePath = "";
                            }
                        }
                        Repeater {
                            model: player.subtitleTracks
                            MenuItem {
                                text: "Track " + (index + 1)
                                onTriggered: player.activeSubtitleTrack = index
                            }
                        }
                    }
                }

                Button {
                    flat: true
                    text: Settings.videoMuted ? "🔇" : "🔊"
                    onClicked: Settings.videoMuted = !Settings.videoMuted
                }
                Slider {
                    Layout.preferredWidth: 80
                    from: 0.0; to: 1.0
                    value: Settings.videoVolume
                    onMoved: Settings.videoVolume = value
                }
                Button {
                    flat: true
                    text: vpRoot.fullscreenActive ? "🗗" : "⛶"
                    onClicked: {
                        vpRoot.fullscreenActive = !vpRoot.fullscreenActive;
                        vpRoot.toggleFullscreenRequested(vpRoot.fullscreenActive);
                    }
                }
                Button {
                    flat: true
                    text: vpRoot.miniOnTop ? "📌*" : "📌"
                    ToolTip.visible: hovered
                    ToolTip.text: "Always-on-top mini player"
                    onClicked: {
                        vpRoot.miniOnTop = !vpRoot.miniOnTop;
                        vpRoot.toggleAlwaysOnTopRequested(vpRoot.miniOnTop);
                    }
                }
                Button {
                    flat: true
                    text: "⋯"
                    onClicked: moreMenu.open()
                    Menu {
                        id: moreMenu
                        Menu {
                            title: "Speed (" + vpRoot.playbackRate + "x)"
                            Repeater {
                                model: [0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 2.0]
                                MenuItem {
                                    text: modelData + "x"
                                    onTriggered: {
                                        vpRoot.playbackRate = modelData;
                                        player.playbackRate = modelData;
                                    }
                                }
                            }
                        }
                        Menu {
                            title: "Audio Track"
                            Repeater {
                                model: player.audioTracks
                                MenuItem {
                                    text: "Audio " + (index + 1)
                                    onTriggered: player.activeAudioTrack = index
                                }
                            }
                        }
                        MenuItem {
                            text: "Rotate 90°"
                            onTriggered: vpRoot.videoRotation = (vpRoot.videoRotation + 90) % 360
                        }
                        MenuItem {
                            text: vpRoot.fitMode === VideoOutput.PreserveAspectFit ? "Zoom: Fill" : "Zoom: Fit"
                            onTriggered: vpRoot.fitMode = (vpRoot.fitMode === VideoOutput.PreserveAspectFit
                                                            ? VideoOutput.PreserveAspectCrop
                                                            : VideoOutput.PreserveAspectFit)
                        }
                        MenuItem {
                            text: "Save frame as photo"
                            onTriggered: MediaActions.saveVideoFrameAsPhoto(vpRoot.currentItem.path, player.position)
                        }
                        MenuItem {
                            text: "Open in Explorer"
                            onClicked: MediaActions.openInExplorer(vpRoot.currentItem.path)
                        }
                        MenuItem { text: "Trim (Phase 7)"; enabled: false }
                        MenuItem { text: "Play as audio (Phase 4)"; enabled: false }
                        MenuItem { text: "Add to playlist (Phase 4)"; enabled: false }
                    }
                }
            }
        }
    }
}
