import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: settingsDlg
    title: "Settings"
    modal: true
    width: Math.min(parent.width - 32, 560)
    height: Math.min(parent.height - 48, 560)
    anchors.centerIn: parent
    standardButtons: Dialog.Close

    signal openFoldersRequested()

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            width: availableWidth
            spacing: 16

            GroupBox {
                Layout.fillWidth: true
                title: "Appearance"
                RowLayout {
                    anchors.fill: parent
                    Label { text: "Theme:"; Layout.fillWidth: true }
                    ComboBox {
                        model: ["System", "Light", "Dark"]
                        currentIndex: Settings.themeMode === "light" ? 1 : (Settings.themeMode === "dark" ? 2 : 0)
                        onActivated: (idx) => {
                            Settings.themeMode = idx === 1 ? "light" : (idx === 2 ? "dark" : "system");
                        }
                    }
                }
            }

            GroupBox {
                Layout.fillWidth: true
                title: "Thumbnails & Cache"
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 10
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: "Tile size (" + Settings.thumbnailSize + " px)"; Layout.fillWidth: true }
                        Slider {
                            from: 96; to: 320; stepSize: 8
                            value: Settings.thumbnailSize
                            onMoved: Settings.thumbnailSize = Math.round(value)
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: "Cache limit (" + Settings.cacheLimitMb + " MB)"; Layout.fillWidth: true }
                        Slider {
                            from: 128; to: 4096; stepSize: 128
                            value: Settings.cacheLimitMb
                            onMoved: Settings.cacheLimitMb = Math.round(value)
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            text: "Current cache usage: " + Settings.cacheUsageMb.toFixed(1) + " MB"
                            Layout.fillWidth: true
                        }
                        Button {
                            text: "Rebuild thumbnails"
                            onClicked: Settings.rebuildThumbnails()
                        }
                    }
                }
            }

            GroupBox {
                Layout.fillWidth: true
                title: "Library"
                RowLayout {
                    anchors.fill: parent
                    Label { text: Library.foldersModel.count + " active folder(s)"; Layout.fillWidth: true }
                    Button {
                        text: "Manage Library Folders"
                        onClicked: {
                            settingsDlg.close();
                            settingsDlg.openFoldersRequested();
                        }
                    }
                }
            }

            GroupBox {
                Layout.fillWidth: true
                title: "About"
                ColumnLayout {
                    Label { text: AppInfo.appName + "  v" + AppInfo.version; font.bold: true }
                    Label { text: "C++20 + Qt 6 + SQLite WAL + LGPL Dynamic Media Pipeline"; opacity: 0.75 }
                }
            }
        }
    }
}
