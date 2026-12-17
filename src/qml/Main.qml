import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "components"
import "views"

ApplicationWindow {
    id: root
    width: 1240
    height: 820
    minimumWidth: 420
    minimumHeight: 560
    visible: true
    title: AppInfo.appName

    property int currentTab: 0 // 0=Pictures, 1=Albums, 2=Collections, 3=Menu

    readonly property bool isDark: Settings.darkMode
    readonly property color bgColor: isDark ? "#0A0C11" : "#F1F4F9"
    readonly property color cardColor: isDark ? "#171B24" : "#FFFFFF"
    readonly property color surfaceAlt: isDark ? "#202634" : "#E3E9F3"
    readonly property color accentColor: isDark ? "#6C9BFF" : "#1B4B9C"
    readonly property color textPrimary: isDark ? "#F2F5FA" : "#111621"
    readonly property color textSecondary: isDark ? "#9CA5B7" : "#5B6475"

    color: bgColor

    FolderDialog {
        id: singleFolderDialog
        title: "Add Library Folder"
        onAccepted: Library.addFolderUrl(selectedFolder)
    }

    Connections {
        target: Library
        function onOverlapPromptRequested() { mergeDialog.open() }
        function onNavigateToPicturesRequested() { root.currentTab = 0; }
    }

    // Main Gallery Shell
    Item {
        anchors.fill: parent
        visible: !photoViewer.visible && !videoPlayer.visible

        // Top Bar
        Rectangle {
            id: topBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 64
            color: root.bgColor

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                spacing: 10

                Label {
                    text: Library.activeFilterLabel !== "" ? Library.activeFilterLabel : AppInfo.appName
                    font.pixelSize: 21
                    font.bold: true
                    color: root.textPrimary
                }

                Button {
                    visible: Library.activeFilterLabel !== ""
                    text: "✕ All"
                    onClicked: Library.clearGalleryFilter()
                }

                Item { Layout.fillWidth: true }

                TextField {
                    placeholderText: "Search photos, videos, places..."
                    Layout.preferredWidth: Math.min(280, root.width * 0.32)
                    onTextChanged: Library.setSearchText(text)
                }

                Button {
                    text: "+"
                    ToolTip.visible: hovered
                    ToolTip.text: "Add folder / album"
                    onClicked: singleFolderDialog.open()
                }

                Button {
                    text: "⋮"
                    onClicked: topMenu.open()
                    Menu {
                        id: topMenu
                        Menu {
                            title: "Sort by"
                            MenuItem { text: "Newest first"; checkable: true; checked: Library.sortOrder === 0; onTriggered: Library.setSortOrder(0) }
                            MenuItem { text: "Oldest first"; checkable: true; checked: Library.sortOrder === 1; onTriggered: Library.setSortOrder(1) }
                            MenuItem { text: "Name (A-Z)"; checkable: true; checked: Library.sortOrder === 2; onTriggered: Library.setSortOrder(2) }
                            MenuItem { text: "File size"; checkable: true; checked: Library.sortOrder === 3; onTriggered: Library.setSortOrder(3) }
                        }
                        Menu {
                            title: "Filter"
                            MenuItem { text: "All media"; checkable: true; checked: Library.typeFilter === 0; onTriggered: Library.setTypeFilter(0) }
                            MenuItem { text: "Photos only"; checkable: true; checked: Library.typeFilter === 1; onTriggered: Library.setTypeFilter(1) }
                            MenuItem { text: "Videos only"; checkable: true; checked: Library.typeFilter === 2; onTriggered: Library.setTypeFilter(2) }
                            MenuItem { text: "Favourites"; checkable: true; checked: Library.typeFilter === 3; onTriggered: Library.setTypeFilter(3) }
                        }
                        MenuSeparator {}
                        MenuItem { text: "Library Folders (" + Library.foldersModel.count + ")"; onTriggered: foldersSheet.open() }
                        MenuItem { text: "Settings"; onTriggered: settingsDlg.open() }
                    }
                }
            }
        }

        // Content Stack
        StackLayout {
            anchors.top: topBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            anchors.bottomMargin: 82
            currentIndex: Library.isEmpty ? 0 : (root.currentTab + 1)

            EmptyLibraryView {
                accentColor: root.accentColor
                cardColor: root.cardColor
                textPrimary: root.textPrimary
                textSecondary: root.textSecondary
                onAddFirstFolderClicked: singleFolderDialog.open()
            }

            PicturesView {
                cardColor: root.cardColor
                surfaceAlt: root.surfaceAlt
                accentColor: root.accentColor
                textPrimary: root.textPrimary
                textSecondary: root.textSecondary
                onOpenPhoto: (row) => photoViewer.openAt(row)
                onOpenVideo: (row) => videoPlayer.openAt(row)
            }

            AlbumsView {
                cardColor: root.cardColor
                surfaceAlt: root.surfaceAlt
                accentColor: root.accentColor
                textPrimary: root.textPrimary
                textSecondary: root.textSecondary
            }

            CollectionsView {
                cardColor: root.cardColor
                accentColor: root.accentColor
                textPrimary: root.textPrimary
                textSecondary: root.textSecondary
            }

            MenuView {
                cardColor: root.cardColor
                accentColor: root.accentColor
                textPrimary: root.textPrimary
                textSecondary: root.textSecondary
                onOpenSettingsRequested: settingsDlg.open()
                onOpenFoldersRequested: foldersSheet.open()
            }
        }

        // Floating Rounded Pill Navigation Bar (Pictures, Albums, Collections, Menu)
        Rectangle {
            id: pillNav
            visible: !Library.isEmpty
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 18
            height: 54
            width: Math.min(parent.width - 32, navRow.implicitWidth + 16)
            radius: 27
            color: root.isDark ? "#E61B202B" : "#F2FFFFFF"
            border.color: root.isDark ? "#2A3142" : "#DCE3EE"
            border.width: 1

            RowLayout {
                id: navRow
                anchors.centerIn: parent
                spacing: 4

                Repeater {
                    model: ["Pictures", "Albums", "Collections", "Menu"]
                    delegate: Rectangle {
                        height: 42
                        implicitWidth: tabLbl.implicitWidth + 28
                        radius: 21
                        color: root.currentTab === index ? Qt.alpha(root.accentColor, 0.16) : "transparent"

                        Label {
                            id: tabLbl
                            anchors.centerIn: parent
                            text: modelData
                            font.pixelSize: 13
                            font.bold: root.currentTab === index
                            color: root.currentTab === index ? root.accentColor : root.textSecondary
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: root.currentTab = index
                        }
                    }
                }
            }
        }
    }

    PhotoViewer {
        id: photoViewer
        anchors.fill: parent
        onToggleFullscreenRequested: (fs) => root.visibility = fs ? Window.FullScreen : Window.Windowed
    }

    VideoPlayer {
        id: videoPlayer
        anchors.fill: parent
        onToggleFullscreenRequested: (fs) => root.visibility = fs ? Window.FullScreen : Window.Windowed
        onToggleAlwaysOnTopRequested: (onTop) => {
            if (onTop) {
                root.flags = root.flags | Qt.WindowStaysOnTopHint;
                root.width = 480;
                root.height = 300;
            } else {
                root.flags = root.flags & ~Qt.WindowStaysOnTopHint;
                root.width = 1240;
                root.height = 820;
            }
        }
    }

    FoldersSheet {
        id: foldersSheet
        cardColor: root.cardColor
        textPrimary: root.textPrimary
        textSecondary: root.textSecondary
        accentColor: root.accentColor
        onRequestAddFolder: singleFolderDialog.open()
    }

    SettingsDialog {
        id: settingsDlg
        onOpenFoldersRequested: foldersSheet.open()
    }

    Dialog {
        id: mergeDialog
        title: "Overlapping Library Folder"
        modal: true
        anchors.centerIn: parent
        standardButtons: Dialog.Yes | Dialog.No
        Label {
            text: Library.pendingMergeMessage
            wrapMode: Text.WordWrap
        }
        onAccepted: Library.confirmPendingMerge()
        onRejected: Library.dismissPendingMerge()
    }
}
