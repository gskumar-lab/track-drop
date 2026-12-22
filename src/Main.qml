import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1120
    height: 720
    minimumWidth: 780
    minimumHeight: 540
    visible: true
    title: qsTr("Spool")
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft

    function load() {
        if (urlField.text.trim() !== "")
            backend.fetchPlaylist()
    }

    function statusText() {
        switch (backend.statusCode) {
        case "fetching": return qsTr("Reading the Spotify playlist…")
        case "fetched": return qsTr("%Ln tracks loaded", "", backend.tracks.length)
        case "empty": return qsTr("No tracks found in that link")
        case "downloading":
            return qsTr("Downloading… %1 of %2 finished")
                .arg(backend.downloadedCount + backend.skippedCount + backend.failedCount)
                .arg(backend.limit > 0 ? Math.min(backend.limit, backend.tracks.length) : backend.tracks.length)
        case "done":
            return qsTr("Finished: %1 downloaded, %2 already present, %3 failed")
                .arg(backend.downloadedCount).arg(backend.skippedCount).arg(backend.failedCount)
        case "done_with_errors":
            return qsTr("Finished with errors: %1 downloaded, %2 already present, %3 failed")
                .arg(backend.downloadedCount).arg(backend.skippedCount).arg(backend.failedCount)
        case "error": return qsTr("Error: %1").arg(backend.statusDetail)
        case "cancelled": return qsTr("Cancelled.")
        default: return qsTr("Paste a Spotify link and press Load")
        }
    }

    function statusColor() {
        if (backend.statusCode === "error" || backend.statusCode === "done_with_errors")
            return theme.colors.red || theme.foreground
        if (backend.statusCode === "done" || backend.statusCode === "fetched")
            return theme.colors.green || theme.foreground
        return theme.foreground
    }

    function trackColor(status) {
        switch (status) {
        case "done": return theme.colors.green || theme.foreground
        case "matched":
        case "downloading": return theme.colors.blue || theme.foreground
        case "searching": return theme.colors.yellow || theme.foreground
        case "error": return theme.colors.red || theme.foreground
        default: return theme.colors.muted || theme.foreground
        }
    }

    function trackStatusText(status) {
        switch (status) {
        case "pending": return qsTr("Waiting")
        case "searching": return qsTr("Matching")
        case "matched": return qsTr("Matched")
        case "downloading": return qsTr("Downloading")
        case "done": return qsTr("Saved")
        case "skipped": return qsTr("Already there")
        case "error": return qsTr("Failed")
        default: return status
        }
    }

    Shortcut { sequence: "F1"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+L"; onActivated: { urlField.forceActiveFocus(); urlField.selectAll() } }
    Shortcut { sequence: "Ctrl+Return"; onActivated: win.load() }
    Shortcut { sequence: "Ctrl+S"; enabled: !backend.busy && backend.tracks.length > 0 && backend.ready; onActivated: backend.downloadAll() }
    Shortcut { sequence: "Ctrl+O"; onActivated: backend.chooseOutputDir() }
    Shortcut { sequence: "Ctrl+E"; onActivated: backend.openOutputFolder() }
    Shortcut { sequence: "Escape"; enabled: help.opened || backend.busy;
               onActivated: help.opened ? help.close() : backend.cancel() }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 12

            RowLayout {
                spacing: 8

                TextField {
                    id: urlField
                    objectName: "urlField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Spotify playlist, album, or track link")
                    text: backend.playlistUrl
                    onTextChanged: backend.playlistUrl = text
                    onAccepted: win.load()
                    selectByMouse: true
                }

                Button {
                    id: loadButton
                    objectName: "loadButton"
                    text: qsTr("Load")
                    enabled: !backend.busy && urlField.text.trim() !== ""
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: win.load()
                }

                Button {
                    text: backend.busy ? qsTr("Cancel") : qsTr("Clear")
                    enabled: backend.busy || urlField.text !== "" || backend.tracks.length > 0
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.busy ? backend.cancel() : backend.clear()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 12

                Rectangle {
                    Layout.preferredWidth: 460
                    Layout.fillHeight: true
                    color: theme.colors.lighter_background || theme.background
                    radius: Math.min(4, theme.radius)
                    border.color: theme.colors.selection
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                objectName: "playlistTitle"
                                text: backend.playlistTitle || qsTr("Track list")
                                font.bold: true
                                font.pixelSize: 16
                                elide: Text.ElideRight
                            }
                            Label {
                                text: qsTr("%Ln tracks", "", backend.tracks.length)
                                color: theme.colors.muted || theme.foreground
                                font.pixelSize: 12
                            }
                        }

                        ListView {
                            id: trackList
                            objectName: "trackList"
                            Layout.fillWidth: true
                            Layout.fillHeight: trackList.count > 0
                            clip: true
                            model: backend.tracks
                            spacing: 2
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                width: ListView.view.width
                                height: 66
                                radius: Math.min(4, theme.radius)
                                color: "transparent"

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 6
                                    spacing: 8

                                    Label {
                                        Layout.preferredWidth: 28
                                        horizontalAlignment: Text.AlignRight
                                        text: (index + 1) + "."
                                        color: theme.colors.muted || theme.foreground
                                        font.pixelSize: 12
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.title || ""
                                            font.bold: modelData.status === "done"
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.error ||
                                                  (modelData.matchTitle && modelData.status !== "pending"
                                                   ? qsTr("Matched: %1 · %2").arg(modelData.matchTitle).arg(modelData.matchChannel)
                                                   : (modelData.artist || ""))
                                            color: modelData.error ? (theme.colors.red || theme.foreground)
                                                                   : (theme.colors.muted || theme.foreground)
                                            font.pixelSize: 12
                                            elide: Text.ElideRight
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.preferredWidth: 88
                                        spacing: 2
                                        Label {
                                            Layout.alignment: Qt.AlignRight
                                            text: win.trackStatusText(modelData.status)
                                            color: win.trackColor(modelData.status)
                                            font.pixelSize: 12
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            Layout.alignment: Qt.AlignRight
                                            text: modelData.duration || ""
                                            color: theme.colors.muted || theme.foreground
                                            font.pixelSize: 11
                                        }
                                    }
                                }
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            Layout.fillHeight: trackList.count === 0
                            visible: trackList.count === 0
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            wrapMode: Text.Wrap
                            color: theme.colors.muted || theme.foreground
                            text: qsTr("Paste a Spotify playlist link above and press Load")
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 12

                    Label {
                        text: qsTr("Output folder")
                        font.bold: true
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        TextField {
                            id: dirField
                            objectName: "dirField"
                            Layout.fillWidth: true
                            text: backend.outputDir
                            onTextChanged: backend.outputDir = text
                            selectByMouse: true
                        }
                        Button {
                            text: qsTr("Browse…")
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.chooseOutputDir()
                        }
                        Button {
                            text: qsTr("Open")
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.openOutputFolder()
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Label { text: qsTr("Format") }
                        ComboBox {
                            id: formatBox
                            objectName: "formatBox"
                            model: ["m4a", "mp3", "opus"]
                            currentIndex: Math.max(0, ["m4a", "mp3", "opus"].indexOf(backend.format))
                            onCurrentIndexChanged: if (currentIndex >= 0) backend.format = formatBox.currentText
                            Material.roundedScale: theme.radius
                        }

                        Label { text: qsTr("Max tracks") }
                        SpinBox {
                            id: limitBox
                            objectName: "limitBox"
                            from: 0
                            to: 1000
                            stepSize: 1
                            value: backend.limit
                            onValueChanged: backend.limit = value
                            ToolTip.text: qsTr("0 downloads every track")
                            ToolTip.visible: hovered
                        }

                        Item { Layout.fillWidth: true }

                        Button {
                            id: downloadButton
                            objectName: "downloadButton"
                            text: qsTr("Download")
                            highlighted: true
                            enabled: !backend.busy && backend.ready && backend.tracks.length > 0
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.downloadAll()
                            contentItem: Label {
                                text: downloadButton.text
                                font: downloadButton.font
                                color: theme.accentForeground
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }

                    ProgressBar {
                        objectName: "progressBar"
                        Layout.fillWidth: true
                        value: backend.progress / 100.0
                        visible: backend.busy || backend.progress > 0
                        Material.accent: theme.accent
                    }

                    Label {
                        objectName: "statusLabel"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: win.statusText()
                        color: win.statusColor()
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: !backend.ready
                        wrapMode: Text.Wrap
                        text: backend.toolError
                        color: theme.colors.red || theme.foreground
                    }

                    Item { Layout.fillHeight: true }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: theme.colors.muted || theme.foreground
                        font.pixelSize: 12
                        text: qsTr("Tracks are matched on YouTube Music by title, artist and duration, then tagged and saved locally. Use only with music you are entitled to download.")
                    }
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        width: 460
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Shortcuts")
                font.bold: true
                font.pixelSize: 18
            }

            Repeater {
                model: [
                    { keys: "Ctrl+L", action: qsTr("Focus the Spotify link") },
                    { keys: "Ctrl+Return", action: qsTr("Load the playlist") },
                    { keys: "Ctrl+S", action: qsTr("Start downloading") },
                    { keys: "Ctrl+O", action: qsTr("Choose the output folder") },
                    { keys: "Ctrl+E", action: qsTr("Open the output folder") },
                    { keys: "Escape", action: qsTr("Cancel the current job") },
                    { keys: "F1 / Ctrl+?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Ctrl+Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 20
                    Label {
                        Layout.preferredWidth: 110
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { Layout.fillWidth: true; text: modelData.action; wrapMode: Text.Wrap }
                }
            }
        }
    }
}
