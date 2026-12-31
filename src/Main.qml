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
    title: qsTr("TrackDrop")
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property real zoomFactor: backend.zoomFactor
    readonly property color subtleText: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.72)
    property bool hideFinished: false
    property bool forceClose: false
    property string trackFilterText: ""
    property string trackFilterKind: "all"
    readonly property bool filterActive: win.hideFinished || win.trackFilterText.trim() !== "" || win.trackFilterKind !== "all"
    readonly property var filteredTracks: {
        const list = backend.tracks || []
        if (!filterActive)
            return list
        const out = []
        for (let i = 0; i < list.length; ++i) {
            if (trackMatchesFilter(list[i]))
                out.push(list[i])
        }
        return out
    }
    readonly property int visibleTrackCount: filteredTracks.length

    function trackMatchesFilter(m) {
        if (!m) return false
        if (win.hideFinished && (m.status === "done" || m.status === "skipped"))
            return false
        if (win.trackFilterKind === "low" && m.confidence !== "low")
            return false
        if (win.trackFilterKind === "error" && m.status !== "error")
            return false
        if (win.trackFilterKind === "pending" && (m.status || "pending") !== "pending")
            return false
        if (win.trackFilterKind === "saved" && m.status !== "done" && m.status !== "skipped")
            return false
        if (win.trackFilterKind === "jiosaavn" && m.matchSource !== "JioSaavn")
            return false
        if (win.trackFilterKind === "youtube" && (m.matchSource || "").indexOf("YouTube") < 0)
            return false
        const q = win.trackFilterText.trim().toLowerCase()
        if (q !== "") {
            const hay = ((m.title || "") + " " + (m.artist || "") + " " + (m.matchTitle || "") + " " + (m.matchChannel || "")).toLowerCase()
            if (hay.indexOf(q) < 0)
                return false
        }
        return true
    }
    onClosing: function(close) {
        if (backend.busy && !win.forceClose) {
            close.accepted = false
            closeConfirmPopup.open()
        }
    }

    function zoomIn() {
        backend.zoomFactor = Math.min(1.75, Math.round((backend.zoomFactor + 0.1) * 10) / 10)
    }

    function zoomOut() {
        backend.zoomFactor = Math.max(0.75, Math.round((backend.zoomFactor - 0.1) * 10) / 10)
    }

    function resetZoom() {
        backend.zoomFactor = 1.0
    }

    function sourceIcon(name) {
        const s = (name || "").toLowerCase()
        if (s.indexOf("jiosaavn") >= 0) return "qrc:/icons/jiosaavn.svg"
        if (s.indexOf("spotify") >= 0) return "qrc:/icons/spotify.svg"
        if (s.indexOf("youtube") >= 0) return "qrc:/icons/youtube.svg"
        if (s.indexOf("deezer") >= 0) return "qrc:/icons/deezer.svg"
        if (s.indexOf("apple") >= 0) return "qrc:/icons/apple.svg"
        if (s.indexOf("soundcloud") >= 0) return "qrc:/icons/soundcloud.svg"
        if (s.indexOf("bandcamp") >= 0) return "qrc:/icons/bandcamp.svg"
        if (s.indexOf("rss") >= 0 || s.indexOf("podcast") >= 0) return "qrc:/icons/rss.svg"
        return ""
    }

    component SourceBadge: Rectangle {
        id: badgeRoot
        property string sourceName: ""
        property bool is320: false
        property int badgeHeight: 26
        property int fontSize: 13
        readonly property string iconSource: win.sourceIcon(sourceName)
        readonly property bool isSaavn: sourceName === "JioSaavn"
        implicitWidth: badgeRow.implicitWidth + 14
        implicitHeight: badgeHeight
        radius: 4
        color: isSaavn ? Qt.rgba(0.2, 0.72, 0.52, 0.18) : theme.colors.selection
        RowLayout {
            id: badgeRow
            anchors.centerIn: parent
            spacing: 5
            Image {
                visible: badgeRoot.iconSource !== ""
                Layout.preferredWidth: badgeRoot.fontSize + 2
                Layout.preferredHeight: badgeRoot.fontSize + 2
                source: badgeRoot.iconSource
                sourceSize.width: badgeRoot.fontSize + 2
                sourceSize.height: badgeRoot.fontSize + 2
                smooth: true
            }
            Label {
                text: badgeRoot.sourceName + (badgeRoot.is320 ? " 320k" : "")
                color: badgeRoot.isSaavn ? (theme.colors.green || theme.accent) : theme.accent
                font.pixelSize: badgeRoot.fontSize
                font.bold: true
            }
        }
    }

    component PrimaryButton: Button {
        id: primaryBtn
        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        opacity: enabled ? 1.0 : 0.45
        HoverHandler {
            enabled: primaryBtn.enabled
            cursorShape: Qt.PointingHandCursor
        }
        background: Rectangle {
            implicitWidth: Math.max(88, primaryBtn.implicitContentWidth + 24)
            implicitHeight: 36
            radius: Math.min(4, theme.radius)
            color: primaryBtn.down ? Qt.darker(theme.accent, 1.18)
                 : (primaryBtn.hovered ? Qt.lighter(theme.accent, 1.18) : theme.accent)
            border.color: primaryBtn.hovered ? Qt.lighter(theme.accent, 1.35) : "transparent"
            border.width: primaryBtn.hovered ? 1 : 0
            Behavior on color { ColorAnimation { duration: 100 } }
        }
        contentItem: Label {
            text: primaryBtn.text
            font.family: primaryBtn.font.family
            font.pixelSize: primaryBtn.font.pixelSize
            font.bold: true
            color: theme.accentForeground
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    component ActionButton: Button {
        id: actionBtn
        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        opacity: enabled ? 1.0 : 0.45
        HoverHandler {
            enabled: actionBtn.enabled
            cursorShape: Qt.PointingHandCursor
        }
        background: Rectangle {
            implicitWidth: Math.max(76, actionBtn.implicitContentWidth + 24)
            implicitHeight: 36
            radius: Math.min(4, theme.radius)
            color: {
                if (actionBtn.highlighted) {
                    const tint = Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.20)
                    return actionBtn.hovered ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.32) : tint
                }
                const base = theme.colors.lighter_background || theme.colors.selection
                if (actionBtn.down) return Qt.darker(base, 1.18)
                if (actionBtn.hovered) return Qt.lighter(base, 1.28)
                return base
            }
            border.color: (actionBtn.highlighted || actionBtn.hovered) ? theme.accent : theme.colors.selection
            border.width: actionBtn.highlighted ? 2 : 1
            Behavior on color { ColorAnimation { duration: 100 } }
        }
        contentItem: Label {
            text: actionBtn.text
            font.family: actionBtn.font.family
            font.pixelSize: actionBtn.font.pixelSize
            font.bold: actionBtn.highlighted || actionBtn.font.bold
            color: (actionBtn.highlighted || actionBtn.hovered) ? theme.accent : theme.foreground
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    function load() {
        if (urlField.text.trim() !== "") {
            if (backend.linkType === "search") {
                searchPopup.typeFilter = "all"
                searchPopup.selectedUrl = ""
                searchPopup.open()
            }
            backend.fetchPlaylist()
        }
    }

    function statusText() {
        switch (backend.statusCode) {
        case "fetching": return qsTr("Loading tracks…")
        case "searching": return qsTr("Searching…")
        case "fetched": return qsTr("%Ln tracks loaded", "", backend.tracks.length)
        case "empty": return qsTr("No tracks found in that link")
        case "downloading":
            return qsTr("Downloading… %1 of %2 finished")
                .arg(backend.downloadedCount + backend.skippedCount + backend.failedCount)
                .arg(backend.tracks.length)
        case "matching":
            return qsTr("Matching… %1 of %2 finished")
                .arg(backend.downloadedCount + backend.failedCount)
                .arg(backend.tracks.length)
        case "done":
            return qsTr("Finished: %1 downloaded, %2 already present, %3 failed")
                .arg(backend.downloadedCount).arg(backend.skippedCount).arg(backend.failedCount)
        case "matched":
            return backend.lowConfidenceCount > 0
                ? qsTr("Matched: %1 found, %2 low confidence").arg(backend.downloadedCount).arg(backend.lowConfidenceCount)
                : qsTr("Matched: %1 found, %2 failed").arg(backend.downloadedCount).arg(backend.failedCount)
        case "done_with_errors":
            return qsTr("Finished with errors: %1 downloaded, %2 already present, %3 failed")
                .arg(backend.downloadedCount).arg(backend.skippedCount).arg(backend.failedCount)
        case "matched_with_errors":
            return backend.lowConfidenceCount > 0
                ? qsTr("Matched with errors: %1 found, %2 failed, %3 low confidence").arg(backend.downloadedCount).arg(backend.failedCount).arg(backend.lowConfidenceCount)
                : qsTr("Matched with errors: %1 found, %2 failed")
                    .arg(backend.downloadedCount).arg(backend.failedCount)
        case "error": return qsTr("Error: %1").arg(backend.statusDetail)
        case "paused": return qsTr("Paused — %1 of %2 finished").arg(backend.downloadedCount + backend.skippedCount + backend.failedCount).arg(backend.tracks.length)
        case "cancelled": return qsTr("Cancelled.")
        default: return qsTr("Search or paste a link")
        }
    }

    function statusColor() {
        switch (backend.statusCode) {
        case "error":
        case "done_with_errors":
        case "matched_with_errors": return theme.colors.red || theme.foreground
        case "done":
        case "matched":
        case "fetched": return theme.colors.green || theme.foreground
        case "fetching":
        case "paused":
        case "empty": return theme.colors.yellow || theme.foreground
        case "downloading":
        case "matching": return theme.colors.blue || theme.foreground
        case "cancelled": return theme.colors.orange || theme.colors.yellow || theme.foreground
        default: return win.subtleText
        }
    }

    function trackColor(status) {
        switch (status) {
        case "done": return theme.colors.green || theme.foreground
        case "skipped": return theme.colors.cyan || theme.foreground
        case "matched": return theme.colors.magenta || theme.colors.cyan || theme.foreground
        case "downloading": return theme.colors.blue || theme.foreground
        case "searching": return theme.colors.yellow || theme.foreground
        case "error": return theme.colors.red || theme.foreground
        default: return win.subtleText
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

    Connections {
        target: backend
        function onPlaylistChanged() {
            win.trackFilterText = ""
            win.trackFilterKind = "all"
            win.hideFinished = false
        }
        function onImportReceived() {
            win.show()
            win.raise()
            win.requestActivate()
        }
        function onTracksChanged() {
            if (backend.tracks.length === 0) {
                win.trackFilterText = ""
                win.trackFilterKind = "all"
                win.hideFinished = false
            }
        }
        function onPlaylistUrlChanged() {
            if (urlField.text !== backend.playlistUrl)
                urlField.text = backend.playlistUrl
        }
        function onOutputDirChanged() {
            if (dirField.text !== backend.outputDir)
                dirField.text = backend.outputDir
        }
        function onFormatChanged() {
            const idx = ["m4a", "mp3", "opus"].indexOf(backend.format)
            if (idx >= 0 && formatBox.currentIndex !== idx)
                formatBox.currentIndex = idx
        }
        function onQualityChanged() {
            const idx = ["0", "320K", "192K", "128K"].indexOf(backend.quality)
            if (idx >= 0 && qualityBox.currentIndex !== idx)
                qualityBox.currentIndex = idx
        }
        function onMatchJobsChanged() {
            if (matchJobsBox.value !== backend.matchJobs)
                matchJobsBox.value = backend.matchJobs
        }
        function onDownloadJobsChanged() {
            if (downloadJobsBox.value !== backend.downloadJobs)
                downloadJobsBox.value = backend.downloadJobs
        }
        function onEmbedArtChanged() {
            if (artSwitch.checked !== backend.embedArt)
                artSwitch.checked = backend.embedArt
        }
        function onUseSpotifyCoverChanged() {
            if (coverSwitch.checked !== backend.useSpotifyCover)
                coverSwitch.checked = backend.useSpotifyCover
        }
        function onForceOverwriteChanged() {
            if (forceSwitch.checked !== backend.forceOverwrite)
                forceSwitch.checked = backend.forceOverwrite
        }
        function onFilenameTemplateChanged() {
            const idx = templateBox.model.indexOf(backend.filenameTemplate)
            if (idx >= 0 && templateBox.currentIndex !== idx)
                templateBox.currentIndex = idx
        }
        function onRateLimitChanged() {
            const idx = rateLimitBox.values.indexOf(backend.rateLimit)
            if (idx >= 0 && rateLimitBox.currentIndex !== idx)
                rateLimitBox.currentIndex = idx
        }
        function onCookiesSourceChanged() {
            const idx = cookiesBox.values.indexOf(backend.cookiesSource)
            if (idx >= 0 && cookiesBox.currentIndex !== idx)
                cookiesBox.currentIndex = idx
        }
        function onProxyUrlChanged() {
            if (proxyField.text !== backend.proxyUrl)
                proxyField.text = backend.proxyUrl
        }
        function onPipedUrlChanged() {
            if (pipedField.text !== backend.pipedUrl)
                pipedField.text = backend.pipedUrl
        }
        function onExportPlaylistChanged() {
            if (m3u8Switch.checked !== backend.exportPlaylist)
                m3u8Switch.checked = backend.exportPlaylist
        }
        function onSaveLyricsChanged() {
            if (lyricsSwitch.checked !== backend.saveLyrics)
                lyricsSwitch.checked = backend.saveLyrics
        }
        function onEmbedLyricsChanged() {
            if (embedLyricsSwitch.checked !== backend.embedLyrics)
                embedLyricsSwitch.checked = backend.embedLyrics
        }
        function onSponsorBlockChanged() {
            if (sponsorBlockSwitch.checked !== backend.sponsorBlock)
                sponsorBlockSwitch.checked = backend.sponsorBlock
        }
        function onSaveCoverFileChanged() {
            if (saveCoverSwitch.checked !== backend.saveCoverFile)
                saveCoverSwitch.checked = backend.saveCoverFile
        }
        function onTrimSilenceChanged() {
            if (trimSilenceSwitch.checked !== backend.trimSilence)
                trimSilenceSwitch.checked = backend.trimSilence
        }
        function onNormalizeAudioChanged() {
            if (normalizeSwitch.checked !== backend.normalizeAudio)
                normalizeSwitch.checked = backend.normalizeAudio
        }
        function onOpenWhenDoneChanged() {
            if (openWhenDoneSwitch.checked !== backend.openWhenDone)
                openWhenDoneSwitch.checked = backend.openWhenDone
        }
        function onPreferJioSaavnChanged() {
            const idx = backend.preferJioSaavn ? 0 : 1
            if (preferJioSaavnBox.currentIndex !== idx)
                preferJioSaavnBox.currentIndex = idx
        }
        function onCoverSizeChanged() {
            const idx = coverSizeBox.values.indexOf(backend.coverSize)
            if (idx >= 0 && coverSizeBox.currentIndex !== idx)
                coverSizeBox.currentIndex = idx
        }
        function onEnrichMetadataChanged() {
            if (enrichMetadataSwitch.checked !== backend.enrichMetadata)
                enrichMetadataSwitch.checked = backend.enrichMetadata
        }
        function onSpotifyCredentialsChanged() {
            if (clientIdField.text !== backend.spotifyClientId)
                clientIdField.text = backend.spotifyClientId
            if (clientSecretField.text !== backend.spotifyClientSecret)
                clientSecretField.text = backend.spotifyClientSecret
        }
        function onDeezerArlChanged() {
            if (deezerArlField.text !== backend.deezerArl)
                deezerArlField.text = backend.deezerArl
        }
        function onSearchResultsReady() {
            searchPopup.typeFilter = "all"
            searchPopup.sourceFilter = "all"
            searchPopup.selectedUrl = ""
            searchPopup.open()
        }
    }

    function linkTypeLabel() {
        switch (backend.linkType) {
        case "track": return qsTr("Single song")
        case "album": return qsTr("Album")
        case "playlist": return qsTr("Playlist")
        case "artist": return qsTr("Artist")
        case "podcast": return qsTr("Podcast")
        case "search": return qsTr("Search")
        default: return ""
        }
    }

    property bool highlightDeps: false
    Timer {
        id: depsHighlightTimer
        interval: 2200
        onTriggered: win.highlightDeps = false
    }
    function openDependencies() {
        backend.checkTools()
        win.highlightDeps = true
        depsHighlightTimer.restart()
        settingsPopup.open()
        Qt.callLater(function() {
            if (settingsPopupScroll.contentItem) {
                var pos = dependenciesCard.mapToItem(settingsCol, 0, 0)
                var maxY = Math.max(0, settingsCol.height - settingsPopupScroll.height)
                settingsPopupScroll.contentItem.contentY = Math.min(maxY, Math.max(0, pos.y - 12))
            }
        })
    }

    Shortcut { sequence: "F1"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+,"; onActivated: settingsPopup.opened ? settingsPopup.close() : settingsPopup.open() }
    Shortcut { sequences: ["Ctrl++", "Ctrl+=", "Ctrl+Num++"]; onActivated: win.zoomIn() }
    Shortcut { sequences: ["Ctrl+-", "Ctrl+Num+-"]; onActivated: win.zoomOut() }
    Shortcut { sequences: ["Ctrl+0", "Ctrl+Num+0"]; onActivated: win.resetZoom() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: backend.busy ? closeConfirmPopup.open() : Qt.quit() }
    Shortcut { sequence: "Ctrl+L"; onActivated: { urlField.forceActiveFocus(); urlField.selectAll() } }
    Shortcut { sequence: "Ctrl+F"; enabled: backend.tracks.length > 1; onActivated: { trackFilterField.forceActiveFocus(); trackFilterField.selectAll() } }
    Shortcut { sequence: "Ctrl+Return"; onActivated: win.load() }
    Shortcut { sequence: "Ctrl+S"; enabled: !backend.busy && backend.tracks.length > 0 && backend.ready; onActivated: backend.downloadAll() }
    Shortcut { sequence: "Ctrl+O"; onActivated: backend.chooseOutputDir() }
    Shortcut { sequence: "Ctrl+E"; onActivated: backend.openOutputFolder() }
    Shortcut { sequence: "Escape"; enabled: help.opened || settingsPopup.opened || searchPopup.opened || overridePopup.opened || recentPopup.opened || closeConfirmPopup.opened || backend.busy;
               onActivated: help.opened ? help.close() : (settingsPopup.opened ? settingsPopup.close() : (searchPopup.opened ? searchPopup.close() : (overridePopup.opened ? overridePopup.close() : (recentPopup.opened ? recentPopup.close() : (closeConfirmPopup.opened ? closeConfirmPopup.close() : backend.cancel()))))) }

    Item {
        objectName: "rootContent"
        width: parent.width / win.zoomFactor
        height: parent.height / win.zoomFactor
        scale: win.zoomFactor
        transformOrigin: Item.TopLeft
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        DropArea {
            anchors.fill: parent
            onDropped: function(drop) {
                if (backend.busy)
                    return
                let candidate = ""
                if (drop.hasUrls && drop.urls.length > 0)
                    candidate = drop.urls[0].toString()
                else if (drop.hasText)
                    candidate = drop.text.trim()
                if (candidate.indexOf("trackdrop://") === 0)
                    candidate = decodeURIComponent(candidate.slice(12))
                if (candidate !== "" && (candidate.indexOf("http://") === 0
                                         || candidate.indexOf("https://") === 0
                                         || candidate.indexOf("spotify:") === 0
                                         || candidate.indexOf("file://") === 0
                                         || /\.(csv|txt|json)$/i.test(candidate))) {
                    backend.playlistUrl = candidate
                    backend.fetchPlaylist()
                }
            }
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Image {
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    source: "qrc:/trackdrop.svg"
                    sourceSize.width: 28
                    sourceSize.height: 28
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Label {
                        text: qsTr("TrackDrop")
                        font.bold: true
                        font.pixelSize: 17
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Search or paste any music or podcast link to save locally")
                        color: win.subtleText
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }

                ActionButton {
                    id: recentButton
                    objectName: "recentButton"
                    visible: backend.recentHistory.length > 0
                    enabled: !backend.busy
                    text: qsTr("Recent")
                    onClicked: recentPopup.open()
                }

                ActionButton {
                    id: depsButton
                    objectName: "depsButton"
                    text: qsTr("Dependencies")
                    onClicked: win.openDependencies()
                    Rectangle {
                        width: 8
                        height: 8
                        radius: 4
                        color: backend.ready ? (theme.colors.green || "#98c379") : (theme.colors.red || "#e55353")
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.topMargin: 5
                        anchors.rightMargin: 5
                    }
                }

                ActionButton {
                    id: helpButton
                    objectName: "helpButton"
                    text: qsTr("Help")
                    onClicked: help.open()
                }

                ActionButton {
                    id: settingsButton
                    objectName: "settingsButton"
                    text: qsTr("Settings")
                    onClicked: settingsPopup.open()
                    Rectangle {
                        visible: !backend.ready || backend.updateAvailable || backend.updateInstalled
                        width: 8
                        height: 8
                        radius: 4
                        color: !backend.ready ? (theme.colors.red || "#e55353") : (theme.colors.green || "#98c379")
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.topMargin: 5
                        anchors.rightMargin: 5
                    }
                }
            }

            RowLayout {
                spacing: 8

                TextField {
                    id: urlField
                    objectName: "urlField"
                    Layout.fillWidth: true
                    enabled: !backend.busy
                    rightPadding: urlInlineAction.width + 16
                    placeholderText: qsTr("Paste a link or search music or podcasts")
                    text: backend.playlistUrl
                    onTextChanged: if (backend.playlistUrl !== text) backend.playlistUrl = text
                    onAccepted: win.load()
                    selectByMouse: true
                    Item {
                        id: urlInlineAction
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: urlField.text.length > 0 ? 24 : (urlPasteLbl.implicitWidth + 14)
                        height: 24
                        visible: !backend.busy
                        Rectangle {
                            anchors.fill: parent
                            visible: urlField.text.length === 0
                            radius: 4
                            color: urlPasteMouse.containsMouse ? theme.colors.selection : Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.08)
                            Label {
                                id: urlPasteLbl
                                anchors.centerIn: parent
                                text: qsTr("Paste")
                                font.pixelSize: 12
                                font.bold: true
                                color: theme.foreground
                            }
                            MouseArea {
                                id: urlPasteMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    urlField.text = ""
                                    urlField.paste()
                                    urlField.forceActiveFocus()
                                }
                            }
                        }
                        Rectangle {
                            anchors.fill: parent
                            visible: urlField.text.length > 0
                            radius: 12
                            color: urlClearMouse.containsMouse
                                   ? Qt.rgba(0.90, 0.28, 0.28, 0.28)
                                   : Qt.rgba(0.90, 0.28, 0.28, 0.14)
                            Label {
                                anchors.centerIn: parent
                                text: "×"
                                font.pixelSize: 16
                                font.bold: true
                                color: theme.colors.red || "#e55353"
                            }
                            MouseArea {
                                id: urlClearMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    urlField.text = ""
                                    if (backend.tracks.length > 0)
                                        backend.clear()
                                    urlField.forceActiveFocus()
                                }
                            }
                        }
                    }
                }

                PrimaryButton {
                    id: loadButton
                    objectName: "loadButton"
                    Layout.minimumWidth: 118
                    text: backend.busy && backend.statusCode === "searching"
                          ? qsTr("Searching…")
                          : (backend.linkType === "search" ? qsTr("Search") : qsTr("Load"))
                    enabled: !backend.busy && urlField.text.trim() !== ""
                    onClicked: win.load()
                }

                ActionButton {
                    visible: backend.busy
                    text: qsTr("Cancel")
                    onClicked: backend.cancel()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 12

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 750
                    Layout.minimumWidth: 360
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
                            spacing: 8
                            CheckBox {
                                visible: backend.tracks.length > 1
                                enabled: !backend.busy
                                checked: {
                                    if (backend.tracks.length === 0) return true
                                    for (let i = 0; i < backend.tracks.length; ++i)
                                        if (backend.tracks[i].selected === false) return false
                                    return true
                                }
                                onToggled: backend.selectAllTracks(checked)
                                ToolTip.text: qsTr("Select or deselect all tracks")
                                ToolTip.visible: hovered
                            }
                            Label {
                                Layout.fillWidth: true
                                objectName: "playlistTitle"
                                text: backend.playlistTitle || qsTr("Track list")
                                font.bold: true
                                font.pixelSize: 15
                                elide: Text.ElideRight
                            }
                            ActionButton {
                                visible: !backend.busy && backend.tracks.length > 1
                                         && (backend.downloadedCount > 0 || backend.skippedCount > 0 || backend.failedCount > 0)
                                implicitWidth: 74
                                implicitHeight: 26
                                text: qsTr("Remaining")
                                onClicked: backend.selectRemainingTracks()
                            }
                            ActionButton {
                                visible: !backend.busy && backend.failedCount > 0
                                implicitWidth: 56
                                implicitHeight: 26
                                text: qsTr("Failed")
                                onClicked: backend.selectFailedTracks()
                            }
                            ActionButton {
                                visible: backend.tracks.length > 1 && (backend.downloadedCount > 0 || backend.skippedCount > 0)
                                implicitWidth: 78
                                implicitHeight: 26
                                text: win.hideFinished ? qsTr("Show all") : qsTr("Hide saved")
                                onClicked: win.hideFinished = !win.hideFinished
                            }
                            Rectangle {
                                id: lowConfFilterPill
                                objectName: "lowConfFilterPill"
                                visible: backend.lowConfidenceCount > 0
                                implicitWidth: lowConfFilterLabel.implicitWidth + 16
                                implicitHeight: 26
                                radius: Math.min(6, theme.radius)
                                color: win.trackFilterKind === "low"
                                       ? Qt.rgba((theme.colors.yellow || "#e5c07b").r, (theme.colors.yellow || "#e5c07b").g, (theme.colors.yellow || "#e5c07b").b, 0.28)
                                       : (lowConfPillMouse.containsMouse
                                          ? Qt.rgba((theme.colors.yellow || "#e5c07b").r, (theme.colors.yellow || "#e5c07b").g, (theme.colors.yellow || "#e5c07b").b, 0.20)
                                          : Qt.rgba((theme.colors.yellow || "#e5c07b").r, (theme.colors.yellow || "#e5c07b").g, (theme.colors.yellow || "#e5c07b").b, 0.12))
                                border.color: theme.colors.yellow || "#e5c07b"
                                border.width: win.trackFilterKind === "low" ? 1.5 : 1
                                Label {
                                    id: lowConfFilterLabel
                                    anchors.centerIn: parent
                                    text: qsTr("%1 low confidence").arg(backend.lowConfidenceCount)
                                    color: theme.colors.yellow || theme.foreground
                                    font.pixelSize: 12
                                    font.bold: win.trackFilterKind === "low"
                                }
                                MouseArea {
                                    id: lowConfPillMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.trackFilterKind = (win.trackFilterKind === "low" ? "all" : "low")
                                }
                            }
                            Rectangle {
                                objectName: "linkTypeBadge"
                                visible: backend.linkType !== ""
                                implicitWidth: linkTypeText.implicitWidth + 14
                                implicitHeight: linkTypeText.implicitHeight + 6
                                radius: Math.min(4, theme.radius)
                                color: theme.colors.selection
                                Label {
                                    id: linkTypeText
                                    anchors.centerIn: parent
                                    text: win.linkTypeLabel()
                                    color: theme.foreground
                                    font.pixelSize: 11
                                }
                            }
                            Label {
                                text: {
                                    if (win.filterActive && backend.tracks.length > 0)
                                        return qsTr("%1 of %2 shown").arg(win.visibleTrackCount).arg(backend.tracks.length)
                                    var sel = 0
                                    for (var i = 0; i < backend.tracks.length; ++i) {
                                        if (backend.tracks[i].selected !== false)
                                            sel += 1
                                    }
                                    return sel === backend.tracks.length
                                           ? qsTr("%Ln tracks", "", backend.tracks.length)
                                           : qsTr("%1 / %2 selected").arg(sel).arg(backend.tracks.length)
                                }
                                color: win.subtleText
                                font.pixelSize: 12
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            visible: backend.tracks.length > 1
                            spacing: 8
                            TextField {
                                id: trackFilterField
                                objectName: "trackFilterField"
                                Layout.fillWidth: true
                                implicitHeight: 34
                                font.pixelSize: 13
                                rightPadding: trackFilterClear.visible ? 32 : 10
                                placeholderText: qsTr("Filter tracks… (Ctrl+F)")
                                onTextChanged: trackFilterTimer.restart()
                                Connections {
                                    target: win
                                    function onTrackFilterTextChanged() {
                                        if (win.trackFilterText === "" && trackFilterField.text !== "")
                                            trackFilterField.text = ""
                                    }
                                }
                                Timer {
                                    id: trackFilterTimer
                                    interval: 120
                                    repeat: false
                                    onTriggered: if (win.trackFilterText !== trackFilterField.text) win.trackFilterText = trackFilterField.text
                                }
                                selectByMouse: true
                                Rectangle {
                                    id: trackFilterClear
                                    visible: trackFilterField.text.length > 0
                                    anchors.right: parent.right
                                    anchors.rightMargin: 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 22
                                    height: 22
                                    radius: 11
                                    color: trackFilterClearMouse.containsMouse
                                           ? Qt.rgba(0.90, 0.28, 0.28, 0.28)
                                           : Qt.rgba(0.90, 0.28, 0.28, 0.14)
                                    Label {
                                        anchors.centerIn: parent
                                        text: "×"
                                        font.pixelSize: 15
                                        font.bold: true
                                        color: theme.colors.red || "#e55353"
                                    }
                                    MouseArea {
                                        id: trackFilterClearMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            trackFilterField.text = ""
                                            trackFilterField.forceActiveFocus()
                                        }
                                    }
                                }
                            }
                            ComboBox {
                                id: trackFilterBox
                                objectName: "trackFilterBox"
                                Layout.preferredWidth: 162
                                implicitHeight: 34
                                font.pixelSize: 13
                                popup.font.pixelSize: 14
                                model: [
                                    qsTr("All"),
                                    backend.lowConfidenceCount > 0
                                        ? qsTr("Low confidence (%1)").arg(backend.lowConfidenceCount)
                                        : qsTr("Low confidence"),
                                    qsTr("Failed"),
                                    qsTr("Waiting"),
                                    qsTr("Saved"),
                                    "JioSaavn",
                                    "YouTube"
                                ]
                                readonly property var values: ["all", "low", "error", "pending", "saved", "jiosaavn", "youtube"]
                                currentIndex: Math.max(0, values.indexOf(win.trackFilterKind))
                                onActivated: function(index) {
                                    if (index >= 0)
                                        win.trackFilterKind = values[index]
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            visible: backend.playlistWarning !== ""
                            implicitHeight: warnRow.implicitHeight + 16
                            radius: Math.min(4, theme.radius)
                            color: Qt.rgba(0.95, 0.75, 0.25, 0.14)
                            border.color: theme.colors.yellow || "#e0af68"
                            border.width: 1
                            RowLayout {
                                id: warnRow
                                anchors.fill: parent
                                anchors.margins: 8
                                spacing: 10
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: "⚠ " + backend.playlistWarning
                                    color: theme.colors.yellow || theme.foreground
                                    font.pixelSize: 13
                                }
                                ActionButton {
                                    implicitHeight: 28
                                    font.pixelSize: 12
                                    text: qsTr("Browser extension")
                                    onClicked: extensionPopup.open()
                                }
                                ActionButton {
                                    implicitHeight: 28
                                    font.pixelSize: 12
                                    text: qsTr("Open Settings")
                                    onClicked: settingsPopup.open()
                                }
                            }
                        }

                        ListView {
                            id: trackList
                            objectName: "trackList"
                            Layout.fillWidth: true
                            Layout.fillHeight: backend.tracks.length > 0 && win.visibleTrackCount > 0
                            visible: backend.tracks.length > 0 && win.visibleTrackCount > 0
                            clip: true
                            model: win.filterActive ? win.filteredTracks : backend.tracks
                            spacing: 2
                            ScrollBar.vertical: ScrollBar {
                                policy: ScrollBar.AsNeeded
                            }
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                width: ListView.view.width
                                height: 56
                                radius: Math.min(4, theme.radius)
                                color: index % 2 === 1 ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.03) : "transparent"

                                Rectangle {
                                    visible: (modelData.status || "pending") !== "pending"
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.bottom: parent.bottom
                                    anchors.topMargin: 8
                                    anchors.bottomMargin: 8
                                    width: 3
                                    radius: 1.5
                                    color: win.trackColor(modelData.status)
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 10
                                    anchors.topMargin: 4
                                    anchors.bottomMargin: 6
                                    spacing: 8

                                    CheckBox {
                                        checked: modelData.selected !== false
                                        enabled: !backend.busy
                                        onToggled: backend.setTrackSelected(modelData.index, checked)
                                    }

                                    Label {
                                        Layout.preferredWidth: 32
                                        horizontalAlignment: Text.AlignRight
                                        text: (modelData.index || (index + 1)) + "."
                                        color: win.subtleText
                                        font.pixelSize: 12
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.title || ""
                                            font.pixelSize: 14
                                            font.weight: modelData.status === "done" ? Font.DemiBold : Font.Medium
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: modelData.error ||
                                                  (modelData.customUrl
                                                   ? ("✓ " + modelData.customUrl)
                                                   : (modelData.matchTitle && modelData.status !== "pending"
                                                      ? ((modelData.confidence === "low" ? "⚠ " : "✓ ")
                                                         + qsTr("Matched: %1 · %2").arg(modelData.matchTitle).arg(modelData.matchChannel))
                                                      : (modelData.artist || "")))
                                            color: modelData.error ? (theme.colors.red || theme.foreground)
                                                                   : (modelData.confidence === "low"
                                                                      ? (theme.colors.yellow || theme.foreground)
                                                                      : (modelData.matchTitle && modelData.status !== "pending"
                                                                         ? (theme.colors.green || win.subtleText)
                                                                         : win.subtleText))
                                            font.pixelSize: 12
                                            elide: Text.ElideRight
                                        }
                                    }

                                    SourceBadge {
                                        visible: trackList.width >= 480 && !!(modelData.matchSource) && modelData.status !== "pending"
                                        sourceName: modelData.matchSource || ""
                                        is320: Boolean(modelData.match320)
                                        badgeHeight: 22
                                        fontSize: 11
                                    }

                                    ActionButton {
                                        visible: !!(modelData.preview)
                                        implicitWidth: 32
                                        implicitHeight: 28
                                        text: backend.previewingUri === (modelData.uri || "") ? "■" : "▶"
                                        onClicked: backend.togglePreview(modelData.uri || "", modelData.preview || "")
                                    }

                                    ActionButton {
                                        visible: !backend.busy && !modelData.is_podcast
                                        implicitWidth: (modelData.confidence === "low" || modelData.status === "error") ? 76 : 62
                                        implicitHeight: 28
                                        text: (modelData.confidence === "low" || modelData.status === "error")
                                              ? qsTr("Fix match") : qsTr("Match")
                                        ToolTip.visible: hovered
                                        ToolTip.text: qsTr("Choose a different match or paste a link")
                                        onClicked: {
                                            backend.clearCandidates()
                                            overridePopup.searchedCandidates = false
                                            overridePopup.trackIndex = modelData.index
                                            overridePopup.trackTitle = modelData.title || ""
                                            overrideField.text = modelData.customUrl || ""
                                            overridePopup.open()
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.preferredWidth: trackList.width < 420 ? 94 : 120
                                        spacing: 1
                                        RowLayout {
                                            Layout.alignment: Qt.AlignRight
                                            spacing: 5
                                            Rectangle {
                                                width: 7
                                                height: 7
                                                radius: 3.5
                                                color: win.trackColor(modelData.status)
                                            }
                                            Label {
                                                Layout.maximumWidth: trackList.width < 420 ? 80 : 106
                                                text: modelData.status === "downloading" && (modelData.progress || 0) > 0
                                                      ? win.trackStatusText(modelData.status) + " " + modelData.progress + "%"
                                                      : win.trackStatusText(modelData.status)
                                                color: win.trackColor(modelData.status)
                                                font.pixelSize: 12
                                                font.weight: Font.Medium
                                                elide: Text.ElideRight
                                            }
                                        }
                                        Label {
                                            Layout.alignment: Qt.AlignRight
                                            text: modelData.duration || ""
                                            color: win.subtleText
                                            font.pixelSize: 11
                                        }
                                    }
                                }

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 10
                                    height: 2
                                    radius: 1
                                    visible: modelData.status === "downloading"
                                    color: theme.colors.selection

                                    Rectangle {
                                        height: parent.height
                                        radius: parent.radius
                                        width: parent.width * Math.max(0, Math.min(100, modelData.progress || 0)) / 100.0
                                        color: theme.accent
                                    }
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: backend.tracks.length > 0 && win.visibleTrackCount === 0
                            visible: backend.tracks.length > 0 && win.visibleTrackCount === 0
                            spacing: 12
                            Item { Layout.fillHeight: true }
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                color: win.subtleText
                                font.pixelSize: 15
                                text: qsTr("No tracks match this filter")
                            }
                            ActionButton {
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("Reset filter")
                                onClicked: {
                                    win.trackFilterText = ""
                                    win.trackFilterKind = "all"
                                    win.hideFinished = false
                                }
                            }
                            Item { Layout.fillHeight: true }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: backend.tracks.length === 0
                            visible: backend.tracks.length === 0
                            spacing: 14
                            Item { Layout.fillHeight: true }
                            Label {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                                color: win.subtleText
                                font.pixelSize: 15
                                text: qsTr("Search above, paste a link, or drop a URL here")
                            }
                            Flow {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.maximumWidth: 520
                                spacing: 8
                                Repeater {
                                    model: [
                                        { name: "Spotify", icon: "qrc:/icons/spotify.svg" },
                                        { name: "JioSaavn", icon: "qrc:/icons/jiosaavn.svg" },
                                        { name: "YouTube", icon: "qrc:/icons/youtube.svg" },
                                        { name: "Deezer", icon: "qrc:/icons/deezer.svg" },
                                        { name: "Apple", icon: "qrc:/icons/apple.svg" },
                                        { name: "SoundCloud", icon: "qrc:/icons/soundcloud.svg" },
                                        { name: "Bandcamp", icon: "qrc:/icons/bandcamp.svg" },
                                        { name: "RSS", icon: "qrc:/icons/rss.svg" }
                                    ]
                                    delegate: Rectangle {
                                        required property var modelData
                                        implicitWidth: emptySrcRow.implicitWidth + 14
                                        implicitHeight: 26
                                        radius: 4
                                        color: "transparent"
                                        border.color: theme.colors.selection
                                        border.width: 1
                                        RowLayout {
                                            id: emptySrcRow
                                            anchors.centerIn: parent
                                            spacing: 5
                                            Image {
                                                Layout.preferredWidth: 14
                                                Layout.preferredHeight: 14
                                                source: modelData.icon
                                                sourceSize.width: 14
                                                sourceSize.height: 14
                                                smooth: true
                                            }
                                            Label {
                                                text: modelData.name
                                                font.pixelSize: 12
                                                color: win.subtleText
                                            }
                                        }
                                    }
                                }
                            }
                            Item { Layout.fillHeight: true }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 270
                    Layout.minimumWidth: 260
                    Layout.fillHeight: true
                    spacing: 10

                    Rectangle {
                        Layout.fillWidth: true
                        visible: backend.tracks.length > 0
                        implicitHeight: summaryRow.implicitHeight + 20
                        radius: Math.min(4, theme.radius)
                        color: theme.colors.lighter_background || theme.background
                        border.color: theme.colors.selection
                        border.width: 1

                        RowLayout {
                            id: summaryRow
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 10

                            Image {
                                Layout.preferredWidth: 52
                                Layout.preferredHeight: 52
                                visible: backend.playlistCover !== "" && status === Image.Ready
                                source: backend.playlistCover
                                asynchronous: true
                                fillMode: Image.PreserveAspectCrop
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3
                                Label {
                                    Layout.fillWidth: true
                                    text: backend.playlistTitle || qsTr("Track list")
                                    font.bold: true
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: backend.playlistSubtitle !== ""
                                    text: backend.playlistSubtitle
                                    color: win.subtleText
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                                RowLayout {
                                    spacing: 10
                                    RowLayout {
                                        spacing: 4
                                        Rectangle {
                                            width: 6; height: 6; radius: 3
                                            color: theme.colors.green || theme.foreground
                                        }
                                        Label {
                                            text: ((backend.statusCode === "matching" || backend.statusCode === "matched" || backend.statusCode === "matched_with_errors")
                                                   ? qsTr("Matched") : qsTr("Saved")) + ": " + backend.downloadedCount
                                            color: theme.colors.green || theme.foreground
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                        }
                                    }
                                    RowLayout {
                                        visible: backend.skippedCount > 0
                                        spacing: 4
                                        Rectangle {
                                            width: 6; height: 6; radius: 3
                                            color: theme.colors.cyan || theme.foreground
                                        }
                                        Label {
                                            text: qsTr("Already there") + ": " + backend.skippedCount
                                            color: theme.colors.cyan || theme.foreground
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                        }
                                    }
                                    RowLayout {
                                        visible: backend.failedCount > 0
                                        spacing: 4
                                        Rectangle {
                                            width: 6; height: 6; radius: 3
                                            color: theme.colors.red || theme.foreground
                                        }
                                        Label {
                                            text: qsTr("Failed") + ": " + backend.failedCount
                                            color: theme.colors.red || theme.foreground
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: outputCardCol.implicitHeight + 24
                        radius: Math.min(4, theme.radius)
                        color: theme.colors.lighter_background || theme.background
                        border.color: theme.colors.selection
                        border.width: 1

                        ColumnLayout {
                            id: outputCardCol
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            Label {
                                text: qsTr("Output folder")
                                font.bold: true
                            }

                            TextField {
                                id: dirField
                                objectName: "dirField"
                                Layout.fillWidth: true
                                enabled: !backend.busy
                                text: backend.outputDir
                                onTextChanged: if (backend.outputDir !== text) backend.outputDir = text
                                selectByMouse: true
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                ActionButton {
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    text: qsTr("Browse…")
                                    enabled: !backend.busy
                                    onClicked: backend.chooseOutputDir()
                                }
                                ActionButton {
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    text: qsTr("Open")
                                    onClicked: backend.openOutputFolder()
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: formatCardCol.implicitHeight + 24
                        radius: Math.min(4, theme.radius)
                        color: theme.colors.lighter_background || theme.background
                        border.color: theme.colors.selection
                        border.width: 1

                        ColumnLayout {
                            id: formatCardCol
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            CheckBox {
                                id: convertSwitch
                                objectName: "convertSwitch"
                                Layout.fillWidth: true
                                enabled: !backend.busy
                                text: qsTr("Convert audio format")
                                checked: backend.convertAudio
                                onToggled: if (backend.convertAudio !== checked) backend.convertAudio = checked
                                font.pixelSize: 14
                            }

                            Label {
                                Layout.fillWidth: true
                                visible: !backend.convertAudio
                                text: qsTr("Keeps original format & quality")
                                color: win.subtleText
                                font.pixelSize: 12
                            }

                            GridLayout {
                                Layout.fillWidth: true
                                visible: backend.convertAudio
                                columns: 2
                                columnSpacing: 8
                                rowSpacing: 4

                                Label {
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    text: qsTr("Format")
                                    font.pixelSize: 12
                                    color: win.subtleText
                                }
                                Label {
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    text: qsTr("Quality")
                                    font.pixelSize: 12
                                    color: win.subtleText
                                }

                                ComboBox {
                                    id: formatBox
                                    objectName: "formatBox"
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    enabled: !backend.busy && backend.convertAudio
                                    font.pixelSize: 14
                                    popup.font.pixelSize: 15
                                    model: ["m4a", "mp3", "opus"]
                                    currentIndex: Math.max(0, ["m4a", "mp3", "opus"].indexOf(backend.format))
                                    onActivated: function(index) {
                                        if (index >= 0)
                                            backend.format = model[index]
                                    }
                                    onCurrentIndexChanged: if (currentIndex >= 0 && backend.format !== formatBox.currentText) backend.format = formatBox.currentText
                                }

                                ComboBox {
                                    id: qualityBox
                                    objectName: "qualityBox"
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    enabled: !backend.busy && backend.convertAudio
                                    font.pixelSize: 14
                                    popup.font.pixelSize: 15
                                    model: [qsTr("Best"), "320k", "192k", "128k"]
                                    readonly property var values: ["0", "320K", "192K", "128K"]
                                    currentIndex: Math.max(0, values.indexOf(backend.quality))
                                    onActivated: function(index) {
                                        if (index >= 0)
                                            backend.quality = values[index]
                                    }
                                    onCurrentIndexChanged: if (currentIndex >= 0 && backend.quality !== values[currentIndex]) backend.quality = values[currentIndex]
                                    ToolTip.text: qsTr("Best avoids unnecessary re-encoding when possible")
                                    ToolTip.visible: hovered
                                }
                            }
                        }
                    }

                    Rectangle {
                        objectName: "dependencyBanner"
                        Layout.fillWidth: true
                        visible: !backend.ready || backend.installingDeps || backend.installStatus !== ""
                        implicitHeight: depCol.implicitHeight + 20
                        clip: true
                        radius: Math.min(4, theme.radius)
                        color: theme.colors.lighter_background || theme.background
                        border.color: !backend.ready ? (theme.colors.red || theme.colors.selection) : theme.colors.selection
                        border.width: 1

                        ColumnLayout {
                            id: depCol
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: backend.installStatus !== "" ? backend.installStatus : backend.toolError
                                color: !backend.ready ? (theme.colors.red || theme.foreground) : theme.foreground
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: 8
                                Repeater {
                                    model: backend.dependencies
                                    delegate: Label {
                                        required property var modelData
                                        text: modelData.name + ": " + (modelData.installed
                                              ? qsTr("Installed")
                                              : (modelData.optional ? qsTr("Optional") : qsTr("Missing")))
                                        color: modelData.installed
                                               ? (theme.colors.green || theme.foreground)
                                               : (modelData.optional ? (theme.colors.yellow || win.subtleText)
                                                                     : (theme.colors.red || theme.foreground))
                                        font.pixelSize: 12
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Item { Layout.fillWidth: true }
                                ActionButton {
                                    text: qsTr("Details")
                                    onClicked: win.openDependencies()
                                }
                                ActionButton {
                                    text: qsTr("Recheck")
                                    enabled: !backend.installingDeps
                                    onClicked: backend.checkTools()
                                }
                                ActionButton {
                                    text: backend.installingDeps ? qsTr("Installing…") : qsTr("Install missing")
                                    visible: !backend.ready || backend.installingDeps
                                    enabled: !backend.installingDeps
                                    onClicked: backend.installDependencies()
                                }
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }
                }
            }

            Rectangle {
                id: footerBar
                objectName: "footerBar"
                Layout.fillWidth: true
                implicitHeight: footerRow.implicitHeight + 20
                radius: Math.min(4, theme.radius)
                color: theme.colors.lighter_background || theme.background
                border.color: theme.colors.selection
                border.width: 1

                ProgressBar {
                    objectName: "progressBar"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.leftMargin: 1
                    anchors.rightMargin: 1
                    implicitHeight: 4
                    indeterminate: backend.statusCode === "fetching"
                    value: backend.progress / 100.0
                    visible: backend.busy || backend.progress > 0
                    Material.accent: theme.accent
                }

                RowLayout {
                    id: footerRow
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    anchors.topMargin: 10
                    anchors.bottomMargin: 10
                    spacing: 14

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Label {
                            id: statusLabel
                            objectName: "statusLabel"
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            text: win.statusText()
                            color: win.statusColor()
                            ToolTip.visible: statusHover.containsMouse && truncated
                            ToolTip.text: text
                            MouseArea {
                                id: statusHover
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.NoButton
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            color: win.subtleText
                            font.pixelSize: 11
                            text: qsTr("Music & public RSS podcasts. Use only with audio you are entitled to download.")
                        }
                    }

                    RowLayout {
                        spacing: 8

                        ActionButton {
                            id: retryButton
                            objectName: "retryButton"
                            implicitWidth: Math.max(106, implicitContentWidth + 24)
                            text: qsTr("Retry failed")
                            visible: !backend.busy && backend.failedCount > 0 && backend.ready
                            onClicked: backend.retryFailed()
                        }

                        ActionButton {
                            id: matchOnlyButton
                            objectName: "matchOnlyButton"
                            implicitWidth: Math.max(106, implicitContentWidth + 24)
                            text: qsTr("Match only")
                            visible: !backend.busy && !backend.paused && backend.tracks.length > 0
                                     && backend.linkType !== "podcast"
                                     && backend.failedCount === 0
                                     && backend.statusCode !== "matched"
                                     && backend.statusCode !== "done"
                            enabled: backend.ready
                            onClicked: backend.matchOnly()
                        }

                        ActionButton {
                            id: pauseButton
                            objectName: "pauseButton"
                            implicitWidth: Math.max(92, implicitContentWidth + 24)
                            text: qsTr("Pause")
                            visible: backend.busy && backend.statusCode === "downloading"
                            onClicked: backend.pauseDownload()
                        }

                        PrimaryButton {
                            id: downloadButton
                            objectName: "downloadButton"
                            implicitWidth: Math.max(136, implicitContentWidth + 32)
                            text: backend.paused ? qsTr("Resume") : qsTr("Download")
                            enabled: !backend.busy && backend.ready && backend.tracks.length > 0
                            onClicked: backend.paused ? backend.resumeDownload() : backend.downloadAll()
                        }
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
        font.pixelSize: 16
        width: Math.min(920, win.width - 36)
        height: Math.min(win.height - 40, helpCol.implicitHeight + 48)
        Material.theme: theme.light ? Material.Light : Material.Dark
        Material.accent: theme.accent
        Material.background: theme.background
        Material.foreground: theme.foreground
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ScrollView {
            id: settingsScroll
            anchors.fill: parent
            clip: true
            contentWidth: availableWidth
            ScrollBar.vertical.policy: ScrollBar.AsNeeded

            ColumnLayout {
                id: helpCol
                width: parent.width
                spacing: 16
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true

                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Help & Shortcuts")
                        font.bold: true
                        font.pixelSize: 22
                    }
                    ActionButton {
                        text: qsTr("Close")
                        onClicked: help.close()
                    }
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: help.width >= 680 ? 2 : 1
                    columnSpacing: 18
                    rowSpacing: 16

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.alignment: Qt.AlignTop
                        spacing: 16

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: fmtCardCol.implicitHeight + 32
                            radius: theme.radius
                            color: "transparent"
                            border.color: theme.colors.selection
                            border.width: 1

                            ColumnLayout {
                                id: fmtCardCol
                                anchors.fill: parent
                                anchors.margins: 16
                                spacing: 12

                                Label {
                                    text: qsTr("Formats & quality")
                                    font.bold: true
                                    font.pixelSize: 18
                                    color: theme.accent
                                }

                                Repeater {
                                    model: [
                                        { title: qsTr("Original (default)"), desc: qsTr("Keeps each source's native audio stream with zero re-encoding unless Convert audio format is checked") },
                                        { title: "opus + Best", desc: qsTr("opus + Best — smallest files, no re-encoding loss (Linux, Android, VLC, mpv)") },
                                        { title: "m4a + Best", desc: qsTr("m4a + Best — great balance for iPhone, macOS, and modern players") },
                                        { title: "mp3 + 192k/320k", desc: qsTr("mp3 + 192k/320k — best for older devices and car stereos (128k for smaller files)") }
                                    ]
                                    delegate: ColumnLayout {
                                        required property var modelData
                                        required property int index
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Rectangle {
                                            visible: index > 0
                                            Layout.fillWidth: true
                                            Layout.bottomMargin: 4
                                            height: 1
                                            color: theme.colors.selection
                                        }
                                        Label {
                                            text: modelData.title
                                            font.bold: true
                                            font.pixelSize: 15
                                            color: theme.foreground
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            wrapMode: Text.Wrap
                                            font.pixelSize: 14
                                            color: win.subtleText
                                            text: modelData.desc.indexOf(" — ") >= 0 ? modelData.desc.split(" — ").slice(1).join(" — ") : modelData.desc
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            implicitHeight: tipsCardCol.implicitHeight + 32
                            radius: theme.radius
                            color: "transparent"
                            border.color: theme.colors.selection
                            border.width: 1

                            ColumnLayout {
                                id: tipsCardCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 16
                                spacing: 8

                                Label {
                                    text: qsTr("Search & sources")
                                    font.bold: true
                                    font.pixelSize: 18
                                    color: theme.accent
                                }
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 14
                                    color: win.subtleText
                                    text: qsTr("Type any song, album, artist, or podcast name to search JioSaavn, Deezer, YouTube Music, Apple Podcasts, and Spotify — or paste/drop a link or .csv/.txt/.json file.")
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.topMargin: 4
                                    spacing: 8
                                    Label {
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        font.pixelSize: 13
                                        color: win.subtleText
                                        text: qsTr("Browser extension: send full Spotify playlists & Liked Songs straight to TrackDrop.")
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8
                                        ActionButton {
                                            implicitHeight: 30
                                            font.pixelSize: 13
                                            text: qsTr("Browser extension")
                                            onClicked: {
                                                help.close()
                                                extensionPopup.open()
                                            }
                                        }
                                        ActionButton {
                                            implicitHeight: 30
                                            font.pixelSize: 13
                                            text: qsTr("Copy bookmarklet")
                                            onClicked: backend.copyBookmarklet()
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        implicitHeight: keysCardCol.implicitHeight + 32
                        radius: theme.radius
                        color: "transparent"
                        border.color: theme.colors.selection
                        border.width: 1

                        ColumnLayout {
                            id: keysCardCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 16
                            spacing: 10

                            Label {
                                text: qsTr("Shortcuts")
                                font.bold: true
                                font.pixelSize: 18
                                color: theme.accent
                            }

                            Repeater {
                                model: [
                                    { keys: "Ctrl+L", action: qsTr("Focus the link box") },
                                    { keys: "Ctrl+F", action: qsTr("Filter loaded tracks") },
                                    { keys: "Ctrl+Return", action: qsTr("Load link or run search") },
                                    { keys: "Ctrl+S", action: qsTr("Start downloading") },
                                    { keys: "Ctrl+O", action: qsTr("Choose the output folder") },
                                    { keys: "Ctrl+E", action: qsTr("Open the output folder") },
                                    { keys: "Escape", action: qsTr("Close popup or cancel the current job") },
                                    { keys: "Ctrl+,", action: qsTr("Open settings") },
                                    { keys: "Ctrl++ / Ctrl+-", action: qsTr("Zoom in / out") },
                                    { keys: "Ctrl+0", action: qsTr("Reset zoom") },
                                    { keys: "F1 / Ctrl+?", action: qsTr("Show or hide the shortcuts") },
                                    { keys: "Ctrl+Q", action: qsTr("Quit") }
                                ]
                                delegate: RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    spacing: 12
                                    Rectangle {
                                        Layout.preferredWidth: 148
                                        implicitHeight: 28
                                        radius: Math.max(4, theme.radius - 3)
                                        color: theme.colors.selection
                                        Label {
                                            anchors.centerIn: parent
                                            text: modelData.keys
                                            color: theme.accent
                                            font.bold: true
                                            font.pixelSize: 14
                                        }
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.action
                                        font.pixelSize: 15
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Popup {
        id: extensionPopup
        objectName: "extensionPopup"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 22
        font.pixelSize: 15
        width: Math.min(560, win.width - 36)
        height: Math.min(win.height - 40, extCol.implicitHeight + 44)
        Material.theme: theme.light ? Material.Light : Material.Dark
        Material.accent: theme.accent
        Material.background: theme.background
        Material.foreground: theme.foreground
        property string copiedNotice: ""
        onOpened: copiedNotice = ""
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            id: extCol
            anchors.fill: parent
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Install Browser Extension")
                    font.bold: true
                    font.pixelSize: 19
                }
                ActionButton {
                    text: qsTr("Close")
                    onClicked: extensionPopup.close()
                }
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: 13
                color: win.subtleText
                text: qsTr("Send full Spotify playlists, albums, and Liked Songs straight to TrackDrop in one click.")
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: step1Col.implicitHeight + 24
                radius: theme.radius
                color: "transparent"
                border.color: theme.colors.selection
                border.width: 1
                ColumnLayout {
                    id: step1Col
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.bold: true
                        font.pixelSize: 14
                        color: theme.accent
                        text: qsTr("1. Open your browser's Extensions page")
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                        color: win.subtleText
                        text: qsTr("In Chrome, Brave, or Edge, paste chrome://extensions in the address bar and turn on Developer mode (top-right).")
                    }
                    RowLayout {
                        spacing: 8
                        ActionButton {
                            implicitHeight: 30
                            font.pixelSize: 13
                            text: qsTr("Copy chrome://extensions")
                            onClicked: {
                                backend.copyText("chrome://extensions")
                                extensionPopup.copiedNotice = qsTr("Copied chrome://extensions — paste it in your browser address bar.")
                            }
                        }
                        ActionButton {
                            implicitHeight: 30
                            font.pixelSize: 13
                            text: qsTr("Copy about:debugging")
                            onClicked: {
                                backend.copyText("about:debugging#/runtime/this-firefox")
                                extensionPopup.copiedNotice = qsTr("Copied Firefox URL — paste it in Firefox and click Load Temporary Add-on.")
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: step2Col.implicitHeight + 24
                radius: theme.radius
                color: "transparent"
                border.color: theme.colors.selection
                border.width: 1
                ColumnLayout {
                    id: step2Col
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.bold: true
                        font.pixelSize: 14
                        color: theme.accent
                        text: qsTr("2. Load the extension folder")
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                        color: win.subtleText
                        text: qsTr("Click Open extension folder below, then click Load unpacked in your browser and select that folder.")
                    }
                    PrimaryButton {
                        implicitHeight: 32
                        text: qsTr("Open extension folder")
                        onClicked: backend.openExtensionFolder()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: step3Col.implicitHeight + 24
                radius: theme.radius
                color: "transparent"
                border.color: theme.colors.selection
                border.width: 1
                ColumnLayout {
                    id: step3Col
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 6
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.bold: true
                        font.pixelSize: 14
                        color: theme.accent
                        text: qsTr("3. Send from Spotify")
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                        color: win.subtleText
                        text: qsTr("Open any Spotify playlist, album, or Liked Songs page and click the green Send to TrackDrop button.")
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: extensionPopup.copiedNotice !== ""
                wrapMode: Text.Wrap
                font.pixelSize: 13
                color: theme.colors.green || theme.foreground
                text: extensionPopup.copiedNotice
            }
        }
    }

    Popup {
        id: settingsPopup
        objectName: "settingsPopup"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 22
        font.pixelSize: 16
        width: Math.min(1140, win.width - 32)
        height: Math.min(win.height - 36, settingsCol.implicitHeight + 44)
        Material.theme: theme.light ? Material.Light : Material.Dark
        Material.accent: theme.accent
        Material.background: theme.background
        Material.foreground: theme.foreground
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ScrollView {
            id: settingsPopupScroll
            anchors.fill: parent
            clip: true
            contentWidth: availableWidth
            ScrollBar.vertical.policy: ScrollBar.AsNeeded

            ColumnLayout {
                id: settingsCol
                width: parent.width
                spacing: 16
                LayoutMirroring.enabled: win.rightToLeft
                LayoutMirroring.childrenInherit: true

                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Settings")
                        font.bold: true
                        font.pixelSize: 22
                    }
                    ActionButton {
                        text: qsTr("Close")
                        onClicked: settingsPopup.close()
                    }
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: settingsPopup.width >= 940 ? 3 : (settingsPopup.width >= 680 ? 2 : 1)
                    columnSpacing: 16
                    rowSpacing: 16

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumWidth: 280
                        implicitHeight: dlCardCol.implicitHeight + 32
                        radius: theme.radius
                        color: "transparent"
                        border.color: theme.colors.selection
                        border.width: 1

                        ColumnLayout {
                            id: dlCardCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 16
                            spacing: 10

                            Label {
                                text: qsTr("Downloads & Matching")
                                font.bold: true
                                font.pixelSize: 18
                                color: theme.accent
                            }

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Parallel matching")
                                font.pixelSize: 15
                            }
                            SpinBox {
                                id: matchJobsBox
                                objectName: "matchJobsBox"
                                enabled: !backend.busy
                                from: 1
                                to: 16
                                stepSize: 1
                                value: backend.matchJobs
                                onValueChanged: if (backend.matchJobs !== value) backend.matchJobs = value
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Parallel downloading")
                                font.pixelSize: 15
                            }
                            SpinBox {
                                id: downloadJobsBox
                                objectName: "downloadJobsBox"
                                enabled: !backend.busy
                                from: 1
                                to: 16
                                stepSize: 1
                                value: backend.downloadJobs
                                onValueChanged: if (backend.downloadJobs !== value) backend.downloadJobs = value
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Filename format")
                            font.pixelSize: 15
                        }
                        ComboBox {
                            id: templateBox
                            objectName: "templateBox"
                            enabled: !backend.busy
                            Layout.fillWidth: true
                            font.pixelSize: 15
                            popup.font.pixelSize: 15
                            model: [
                                "{index} - {artist} - {title}",
                                "{disc}-{index} - {artist} - {title}",
                                "{artist} - {title}",
                                "{title}",
                                "{artist}/{album}/{index} - {title}",
                                "{artist}/{album} ({year})/{index} - {title}"
                            ]
                            currentIndex: Math.max(0, model.indexOf(backend.filenameTemplate))
                            onActivated: function(index) {
                                if (index >= 0)
                                    backend.filenameTemplate = model[index]
                            }
                            onCurrentIndexChanged: if (currentIndex >= 0 && backend.filenameTemplate !== currentText) backend.filenameTemplate = currentText
                        }

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Preview: %1").arg(
                                backend.filenameTemplate
                                    .replace(/\{index\}/g, "01")
                                    .replace(/\{disc\}/g, "01")
                                    .replace(/\{artist\}/g, "Artist")
                                    .replace(/\{title\}/g, "Song")
                                    .replace(/\{album\}/g, "Album")
                                    .replace(/\{year\}/g, "2025")
                                + "." + backend.format
                            )
                            color: win.subtleText
                            font.pixelSize: 14
                            elide: Text.ElideRight
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Download speed limit")
                                font.pixelSize: 15
                            }
                            ComboBox {
                                id: rateLimitBox
                                objectName: "rateLimitBox"
                                enabled: !backend.busy
                                Layout.preferredWidth: 140
                                font.pixelSize: 15
                                popup.font.pixelSize: 15
                                model: [qsTr("Unlimited"), "5M", "2M", "1M", "500K"]
                                readonly property var values: ["", "5M", "2M", "1M", "500K"]
                                currentIndex: Math.max(0, values.indexOf(backend.rateLimit))
                                onActivated: function(index) {
                                    if (index >= 0)
                                        backend.rateLimit = values[index]
                                }
                                onCurrentIndexChanged: if (currentIndex >= 0 && backend.rateLimit !== values[currentIndex]) backend.rateLimit = values[currentIndex]
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Audio source")
                                font.pixelSize: 15
                                elide: Text.ElideRight
                            }
                            ComboBox {
                                id: preferJioSaavnBox
                                objectName: "preferJioSaavnBox"
                                enabled: !backend.busy
                                Layout.preferredWidth: 162
                                font.pixelSize: 15
                                popup.font.pixelSize: 15
                                model: [qsTr("JioSaavn (320k)"), qsTr("YouTube Music")]
                                readonly property var values: [true, false]
                                currentIndex: backend.preferJioSaavn ? 0 : 1
                                onActivated: function(index) {
                                    if (index >= 0)
                                        backend.preferJioSaavn = values[index]
                                }
                                onCurrentIndexChanged: if (currentIndex >= 0 && backend.preferJioSaavn !== values[currentIndex]) backend.preferJioSaavn = values[currentIndex]
                            }
                        }

                        Switch {
                            id: forceSwitch
                            objectName: "forceSwitch"
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            font.pixelSize: 15
                            text: qsTr("Overwrite existing files")
                            checked: backend.forceOverwrite
                            onToggled: if (backend.forceOverwrite !== checked) backend.forceOverwrite = checked
                        }

                        Switch {
                            id: openWhenDoneSwitch
                            objectName: "openWhenDoneSwitch"
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            font.pixelSize: 15
                            text: qsTr("Open output folder when done")
                            checked: backend.openWhenDone
                            onToggled: if (backend.openWhenDone !== checked) backend.openWhenDone = checked
                        }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumWidth: 280
                        implicitHeight: audioCardCol.implicitHeight + 32
                        radius: theme.radius
                        color: "transparent"
                        border.color: theme.colors.selection
                        border.width: 1

                        ColumnLayout {
                            id: audioCardCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 16
                            spacing: 8

                            Label {
                                text: qsTr("Audio & Metadata")
                                font.bold: true
                                font.pixelSize: 18
                                color: theme.accent
                            }

                        Switch {
                            id: artSwitch
                            objectName: "artSwitch"
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            font.pixelSize: 15
                            text: qsTr("Embed cover art")
                            checked: backend.embedArt
                            onToggled: if (backend.embedArt !== checked) backend.embedArt = checked
                        }

                        Switch {
                            id: coverSwitch
                            objectName: "coverSwitch"
                            Layout.fillWidth: true
                            enabled: !backend.busy && backend.embedArt
                            font.pixelSize: 15
                            text: qsTr("Use Spotify cover art")
                            checked: backend.useSpotifyCover
                            onToggled: if (backend.useSpotifyCover !== checked) backend.useSpotifyCover = checked
                        }

                        Switch {
                            id: saveCoverSwitch
                            objectName: "saveCoverSwitch"
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            font.pixelSize: 15
                            text: qsTr("Save cover.jpg in album/playlist folder")
                            checked: backend.saveCoverFile
                            onToggled: if (backend.saveCoverFile !== checked) backend.saveCoverFile = checked
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Cover art size")
                                font.pixelSize: 15
                            }
                            ComboBox {
                                id: coverSizeBox
                                objectName: "coverSizeBox"
                                enabled: !backend.busy && (backend.embedArt || backend.saveCoverFile)
                                Layout.preferredWidth: 140
                                font.pixelSize: 15
                                popup.font.pixelSize: 15
                                model: [qsTr("Original"), qsTr("640 px"), qsTr("300 px")]
                                readonly property var values: [0, 640, 300]
                                currentIndex: Math.max(0, values.indexOf(backend.coverSize))
                                onActivated: function(index) {
                                    if (index >= 0)
                                        backend.coverSize = values[index]
                                }
                                onCurrentIndexChanged: if (currentIndex >= 0 && backend.coverSize !== values[currentIndex]) backend.coverSize = values[currentIndex]
                            }
                        }

                        Switch {
                            id: enrichMetadataSwitch
                            objectName: "enrichMetadataSwitch"
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            font.pixelSize: 15
                            text: qsTr("Enrich tags via MusicBrainz")
                            checked: backend.enrichMetadata
                            onToggled: if (backend.enrichMetadata !== checked) backend.enrichMetadata = checked
                        }

                        Switch {
                            id: lyricsSwitch
                            objectName: "lyricsSwitch"
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            font.pixelSize: 15
                            text: qsTr("Save .lrc lyrics")
                            checked: backend.saveLyrics
                            onToggled: if (backend.saveLyrics !== checked) backend.saveLyrics = checked
                        }

                        Switch {
                            id: embedLyricsSwitch
                            objectName: "embedLyricsSwitch"
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            font.pixelSize: 15
                            text: qsTr("Embed lyrics in audio tags")
                            checked: backend.embedLyrics
                            onToggled: if (backend.embedLyrics !== checked) backend.embedLyrics = checked
                        }

                        Switch {
                            id: sponsorBlockSwitch
                            objectName: "sponsorBlockSwitch"
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            font.pixelSize: 15
                            text: qsTr("Trim intros/outros (SponsorBlock)")
                            checked: backend.sponsorBlock
                            onToggled: if (backend.sponsorBlock !== checked) backend.sponsorBlock = checked
                        }

                        Switch {
                            id: trimSilenceSwitch
                            objectName: "trimSilenceSwitch"
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            font.pixelSize: 15
                            text: qsTr("Trim leading/trailing silence")
                            checked: backend.trimSilence
                            onToggled: if (backend.trimSilence !== checked) backend.trimSilence = checked
                        }

                        Switch {
                            id: normalizeSwitch
                            objectName: "normalizeSwitch"
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            font.pixelSize: 15
                            text: qsTr("Normalize loudness (-14 LUFS)")
                            checked: backend.normalizeAudio
                            onToggled: if (backend.normalizeAudio !== checked) backend.normalizeAudio = checked
                        }

                        Switch {
                            id: m3u8Switch
                            objectName: "m3u8Switch"
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            font.pixelSize: 15
                            text: qsTr("Export .m3u8 playlist")
                            checked: backend.exportPlaylist
                            onToggled: if (backend.exportPlaylist !== checked) backend.exportPlaylist = checked
                        }

                        ActionButton {
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            text: qsTr("Plex / Jellyfin / Navidrome preset")
                            onClicked: {
                                backend.filenameTemplate = "{artist}/{album} ({year})/{index} - {title}"
                                backend.embedArt = true
                                backend.saveCoverFile = true
                                backend.saveLyrics = true
                                backend.embedLyrics = true
                            }
                        }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumWidth: 280
                        spacing: 16

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: netCardCol.implicitHeight + 32
                            radius: theme.radius
                            color: "transparent"
                            border.color: theme.colors.selection
                            border.width: 1

                            ColumnLayout {
                                id: netCardCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 16
                                spacing: 10

                                Label {
                                    text: qsTr("Network & Accounts")
                                    font.bold: true
                                    font.pixelSize: 18
                                    color: theme.accent
                                }

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("YouTube cookies")
                                font.pixelSize: 15
                            }
                            ComboBox {
                                id: cookiesBox
                                objectName: "cookiesBox"
                                enabled: !backend.busy
                                Layout.preferredWidth: 160
                                font.pixelSize: 15
                                popup.font.pixelSize: 15
                                model: [qsTr("None"), "firefox", "chrome", "chromium", "brave", "edge"]
                                readonly property var values: ["", "firefox", "chrome", "chromium", "brave", "edge"]
                                currentIndex: Math.max(0, values.indexOf(backend.cookiesSource))
                                onActivated: function(index) {
                                    if (index >= 0)
                                        backend.cookiesSource = values[index]
                                }
                                onCurrentIndexChanged: if (currentIndex >= 0 && backend.cookiesSource !== values[currentIndex]) backend.cookiesSource = values[currentIndex]
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Label {
                                Layout.preferredWidth: 144
                                text: qsTr("Proxy URL")
                                font.pixelSize: 15
                            }
                            TextField {
                                id: proxyField
                                Layout.fillWidth: true
                                enabled: !backend.busy
                                font.pixelSize: 15
                                placeholderText: qsTr("Optional (e.g. socks5://127.0.0.1:1080)")
                                text: backend.proxyUrl
                                onTextChanged: if (backend.proxyUrl !== text) backend.proxyUrl = text
                                selectByMouse: true
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Label {
                                Layout.preferredWidth: 144
                                text: qsTr("Piped / Invidious")
                                font.pixelSize: 15
                            }
                            TextField {
                                id: pipedField
                                Layout.fillWidth: true
                                enabled: !backend.busy
                                font.pixelSize: 15
                                placeholderText: qsTr("Optional YouTube fallback URL (e.g. https://pipedapi.kavin.rocks)")
                                text: backend.pipedUrl
                                onTextChanged: if (backend.pipedUrl !== text) backend.pipedUrl = text
                                selectByMouse: true
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Label {
                                Layout.preferredWidth: 144
                                text: qsTr("Spotify Client ID")
                                font.pixelSize: 15
                            }
                            TextField {
                                id: clientIdField
                                Layout.fillWidth: true
                                enabled: !backend.busy
                                font.pixelSize: 15
                                placeholderText: qsTr("Optional (for 50+ track playlists)")
                                text: backend.spotifyClientId
                                onTextChanged: if (backend.spotifyClientId !== text) backend.spotifyClientId = text
                                selectByMouse: true
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Label {
                                Layout.preferredWidth: 144
                                text: qsTr("Spotify Client Secret")
                                font.pixelSize: 15
                            }
                            TextField {
                                id: clientSecretField
                                Layout.fillWidth: true
                                enabled: !backend.busy
                                font.pixelSize: 15
                                echoMode: TextInput.Password
                                placeholderText: qsTr("Optional (for 50+ track playlists)")
                                text: backend.spotifyClientSecret
                                onTextChanged: if (backend.spotifyClientSecret !== text) backend.spotifyClientSecret = text
                                selectByMouse: true
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Label {
                                Layout.preferredWidth: 144
                                text: qsTr("Deezer ARL")
                                font.pixelSize: 15
                            }
                            TextField {
                                id: deezerArlField
                                objectName: "deezerArlField"
                                Layout.fillWidth: true
                                enabled: !backend.busy
                                font.pixelSize: 15
                                echoMode: TextInput.Password
                                placeholderText: qsTr("Optional (320k MP3 / FLAC via Deezer)")
                                text: backend.deezerArl
                                onTextChanged: if (backend.deezerArl !== text) backend.deezerArl = text
                                selectByMouse: true
                            }
                        }
                            }
                        }

                        Rectangle {
                            id: dependenciesCard
                            objectName: "dependenciesCard"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            implicitHeight: depCardCol.implicitHeight + 32
                            radius: theme.radius
                            color: "transparent"
                            border.color: win.highlightDeps ? theme.accent : theme.colors.selection
                            border.width: win.highlightDeps ? 2 : 1

                            ColumnLayout {
                                id: depCardCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 16
                                spacing: 8

                                Label {
                                    text: qsTr("Dependencies")
                                    font.bold: true
                                    font.pixelSize: 18
                                    color: theme.accent
                                }

                        Repeater {
                            model: backend.dependencies
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.name
                                    font.pixelSize: 15
                                    ToolTip.visible: hoverHandler.hovered && !!modelData.path
                                    ToolTip.text: modelData.path || ""
                                    HoverHandler { id: hoverHandler }
                                }
                                Label {
                                    text: modelData.installed ? qsTr("Installed")
                                                              : (modelData.optional ? qsTr("Optional") : qsTr("Missing"))
                                    color: modelData.installed
                                           ? (theme.colors.green || theme.foreground)
                                           : (modelData.optional ? (theme.colors.yellow || win.subtleText)
                                                                 : (theme.colors.red || theme.foreground))
                                    font.pixelSize: 15
                                    font.bold: true
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            visible: backend.installingDeps || backend.installStatus !== ""
                            spacing: 8
                            BusyIndicator {
                                running: backend.installingDeps
                                visible: backend.installingDeps
                                implicitWidth: 18
                                implicitHeight: 18
                            }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: backend.installStatus
                                color: theme.colors.muted || theme.foreground
                                font.pixelSize: 14
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            spacing: 6
                            ActionButton {
                                font.pixelSize: 14
                                text: qsTr("Copy log")
                                onClicked: backend.copyDiagnostics()
                            }
                            ActionButton {
                                Layout.fillWidth: true
                                font.pixelSize: 14
                                text: qsTr("Recheck")
                                enabled: !backend.installingDeps
                                onClicked: backend.checkTools()
                            }
                            ActionButton {
                                font.pixelSize: 14
                                text: backend.installingDeps ? qsTr("Installing…") : qsTr("Install missing")
                                enabled: !backend.ready && !backend.installingDeps
                                onClicked: backend.installDependencies()
                            }
                        }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: updatesCol.implicitHeight + 32
                            radius: theme.radius
                            color: "transparent"
                            border.color: theme.colors.selection
                            border.width: 1

                            ColumnLayout {
                                id: updatesCol
                                anchors.fill: parent
                                anchors.margins: 16
                                spacing: 10

                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Updates")
                                        font.bold: true
                                        font.pixelSize: 16
                                        color: theme.accent
                                    }
                                    Label {
                                        text: "v" + backend.appVersion
                                        font.pixelSize: 13
                                        color: win.subtleText
                                    }
                                }

                                CheckBox {
                                    text: qsTr("Check for updates on startup")
                                    font.pixelSize: 14
                                    checked: backend.autoCheckUpdates
                                    onToggled: backend.autoCheckUpdates = checked
                                }

                                Label {
                                    Layout.fillWidth: true
                                    visible: backend.updateStatus !== ""
                                    wrapMode: Text.Wrap
                                    text: backend.updateStatus
                                    font.pixelSize: 14
                                    color: (backend.updateAvailable || backend.updateInstalled)
                                           ? (theme.colors.green || theme.foreground)
                                           : win.subtleText
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    ActionButton {
                                        objectName: "checkUpdatesButton"
                                        font.pixelSize: 14
                                        text: backend.checkingUpdate ? qsTr("Checking…") : qsTr("Check for updates")
                                        enabled: !backend.checkingUpdate && !backend.updatingApp
                                        onClicked: backend.checkForUpdates(false)
                                    }
                                    PrimaryButton {
                                        objectName: "applyUpdateButton"
                                        visible: backend.updateAvailable && !backend.updateInstalled
                                        enabled: !backend.busy && !backend.updatingApp && !backend.checkingUpdate
                                        text: backend.updatingApp ? qsTr("Updating…") : qsTr("Update & Restart")
                                        onClicked: backend.applyUpdate()
                                    }
                                    PrimaryButton {
                                        objectName: "restartAppButton"
                                        visible: backend.updateInstalled
                                        text: qsTr("Restart TrackDrop")
                                        onClicked: backend.restartApp()
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Popup {
        id: overridePopup
        objectName: "overridePopup"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        font.pixelSize: 16
        width: Math.min(820, win.width - 40)
        height: Math.min(win.height - 48, overrideCol.implicitHeight + 48)
        Material.theme: theme.light ? Material.Light : Material.Dark
        Material.accent: theme.accent
        Material.background: theme.background
        Material.foreground: theme.foreground
        property int trackIndex: 0
        property string trackTitle: ""
        property bool searchedCandidates: false
        onOpened: {
            candListView.currentIndex = 0
            overrideField.forceActiveFocus()
        }
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            id: overrideCol
            anchors.fill: parent
            spacing: 14
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Label {
                    text: qsTr("Choose match")
                    font.bold: true
                    font.pixelSize: 22
                }
                Label {
                    Layout.fillWidth: true
                    visible: !backend.loadingCandidates && backend.candidateMatches.length > 0
                    text: qsTr("%1 matches").arg(backend.candidateMatches.length)
                    color: win.subtleText
                    font.pixelSize: 14
                }
                Item {
                    Layout.fillWidth: true
                    visible: backend.loadingCandidates || backend.candidateMatches.length === 0
                }
                ActionButton {
                    text: qsTr("Close")
                    onClicked: overridePopup.close()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: overrideHdrCol.implicitHeight + 20
                radius: theme.radius
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.03)
                border.color: theme.colors.selection
                border.width: 1

                ColumnLayout {
                    id: overrideHdrCol
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: overridePopup.trackTitle
                        color: theme.colors.muted || theme.foreground
                        font.pixelSize: 16
                        elide: Text.ElideRight
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        TextField {
                            id: overrideField
                            Layout.fillWidth: true
                            font.pixelSize: 15
                            rightPadding: overrideClearBtn.visible ? 34 : 12
                            placeholderText: qsTr("Paste a YouTube, JioSaavn, or Deezer link to override automatic matching")
                            selectByMouse: true
                            Keys.onDownPressed: {
                                if (candListView.count > 0) {
                                    candListView.forceActiveFocus()
                                    candListView.currentIndex = 0
                                }
                            }
                            Rectangle {
                                id: overrideClearBtn
                                visible: overrideField.text.length > 0
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                width: 24
                                height: 24
                                radius: 12
                                color: overrideClearMouse.containsMouse
                                       ? Qt.rgba(0.90, 0.28, 0.28, 0.28)
                                       : Qt.rgba(0.90, 0.28, 0.28, 0.14)
                                Label {
                                    anchors.centerIn: parent
                                    text: "×"
                                    font.pixelSize: 16
                                    font.bold: true
                                    color: theme.colors.red || "#e55353"
                                }
                                MouseArea {
                                    id: overrideClearMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        overrideField.text = ""
                                        overrideField.forceActiveFocus()
                                    }
                                }
                            }
                        }
                        ActionButton {
                            text: backend.loadingCandidates ? qsTr("Searching…") : qsTr("Find matches")
                            enabled: !backend.loadingCandidates
                            onClicked: {
                                overridePopup.searchedCandidates = true
                                backend.fetchCandidates(overridePopup.trackIndex)
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 160
                visible: backend.loadingCandidates
                Item { Layout.fillHeight: true }
                BusyIndicator {
                    Layout.alignment: Qt.AlignHCenter
                    running: parent.visible
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Searching…")
                    color: win.subtleText
                    font.pixelSize: 15
                }
                Item { Layout.fillHeight: true }
            }

            Label {
                Layout.fillWidth: true
                Layout.preferredHeight: 120
                visible: !backend.loadingCandidates && overridePopup.searchedCandidates && backend.candidateMatches.length === 0
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: qsTr("No matches found")
                color: win.subtleText
                font.pixelSize: 16
            }

            ListView {
                id: candListView
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(360, count * 76)
                visible: !backend.loadingCandidates && backend.candidateMatches.length > 0
                clip: true
                spacing: 8
                keyNavigationEnabled: true
                model: backend.candidateMatches
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                Keys.onUpPressed: function(event) {
                    if (currentIndex <= 0) {
                        overrideField.forceActiveFocus()
                        event.accepted = true
                    } else {
                        decrementCurrentIndex()
                    }
                }
                Keys.onReturnPressed: {
                    if (currentIndex >= 0 && currentIndex < backend.candidateMatches.length) {
                        overrideField.text = backend.candidateMatches[currentIndex].url || ""
                        backend.setTrackCustomUrl(overridePopup.trackIndex, overrideField.text)
                        overridePopup.close()
                    }
                }
                Keys.onEnterPressed: {
                    if (currentIndex >= 0 && currentIndex < backend.candidateMatches.length) {
                        overrideField.text = backend.candidateMatches[currentIndex].url || ""
                        backend.setTrackCustomUrl(overridePopup.trackIndex, overrideField.text)
                        overridePopup.close()
                    }
                }
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    readonly property bool isCurrent: candListView.currentIndex === index
                    width: ListView.view.width - 12
                    height: 68
                    radius: Math.max(4, theme.radius - 2)
                    color: (candMouse.containsMouse || isCurrent) ? theme.colors.selection : "transparent"
                    border.color: isCurrent ? theme.accent : theme.colors.selection
                    border.width: isCurrent ? 2 : 1
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 12
                        spacing: 12
                        Rectangle {
                            implicitWidth: 48
                            implicitHeight: 48
                            radius: 5
                            clip: true
                            color: theme.colors.selection
                            Image {
                                anchors.fill: parent
                                visible: Boolean(modelData.cover)
                                source: modelData.cover || ""
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                            }
                            Label {
                                anchors.centerIn: parent
                                visible: !modelData.cover
                                text: "♪"
                                color: win.subtleText
                                font.pixelSize: 18
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            Label {
                                Layout.fillWidth: true
                                text: modelData.title || ""
                                font.pixelSize: 16
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: {
                                    var parts = []
                                    if (modelData.channel && modelData.channel !== modelData.source)
                                        parts.push(modelData.channel)
                                    if (modelData.durationText)
                                        parts.push(modelData.durationText)
                                    return parts.join(" · ")
                                }
                                color: win.subtleText
                                font.pixelSize: 14
                                elide: Text.ElideRight
                            }
                        }
                        SourceBadge {
                            visible: Boolean(modelData.source)
                            sourceName: modelData.source || ""
                            is320: Boolean(modelData.jiosaavn_320)
                        }
                        Rectangle {
                            visible: modelData.confidence === "low"
                            implicitWidth: lowConfLbl.implicitWidth + 16
                            implicitHeight: 26
                            radius: 4
                            color: Qt.rgba(0.95, 0.75, 0.25, 0.18)
                            Label {
                                id: lowConfLbl
                                anchors.centerIn: parent
                                text: qsTr("Low confidence")
                                color: theme.colors.yellow || theme.foreground
                                font.pixelSize: 13
                                font.bold: true
                            }
                        }
                        Label {
                            visible: candMouse.containsMouse || isCurrent
                            text: qsTr("Select") + " →"
                            color: theme.accent
                            font.pixelSize: 13
                            font.bold: true
                        }
                    }
                    MouseArea {
                        id: candMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onEntered: candListView.currentIndex = index
                        onClicked: {
                            overrideField.text = modelData.url || ""
                            backend.setTrackCustomUrl(overridePopup.trackIndex, overrideField.text)
                            overridePopup.close()
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Click a match or press ↑/↓ and Enter to select")
                    color: win.subtleText
                    font.pixelSize: 13
                }
                ActionButton {
                    text: qsTr("Cancel")
                    onClicked: overridePopup.close()
                }
                ActionButton {
                    text: qsTr("Save")
                    onClicked: {
                        backend.setTrackCustomUrl(overridePopup.trackIndex, overrideField.text)
                        overridePopup.close()
                    }
                }
            }
        }
    }

    Popup {
        id: searchPopup
        objectName: "searchPopup"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        font.pixelSize: 16
        width: Math.min(980, win.width - 36)
        height: Math.min(win.height - 36, 680)
        Material.theme: theme.light ? Material.Light : Material.Dark
        Material.accent: theme.accent
        Material.background: theme.background
        Material.foreground: theme.foreground
        property string typeFilter: "all"
        property string sourceFilter: "all"
        property string selectedUrl: ""
        readonly property var filteredResults: {
            const out = []
            const list = backend.searchResults || []
            for (let i = 0; i < list.length; i++) {
                const it = list[i]
                if ((typeFilter === "all" || it.type === typeFilter) &&
                    (sourceFilter === "all" || it.source === sourceFilter))
                    out.push(it)
            }
            return out
        }
        function countByType(t) {
            const list = backend.searchResults || []
            if (t === "all") return list.length
            let n = 0
            for (let i = 0; i < list.length; i++) {
                if (list[i].type === t) n++
            }
            return n
        }
        function runInlineSearch() {
            const q = searchAgainField.text.trim()
            if (!q || backend.busy) return
            backend.playlistUrl = q
            backend.fetchPlaylist()
        }
        function openResult(item) {
            if (!item || !item.url) return
            searchPopup.selectedUrl = item.url
            searchPopup.close()
            backend.playlistUrl = item.url
            backend.fetchPlaylist()
        }
        onOpened: {
            if (!backend.playlistUrl.startsWith("http"))
                searchAgainField.text = backend.playlistUrl
            searchListView.currentIndex = 0
            searchAgainField.forceActiveFocus()
        }
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Label {
                    text: qsTr("Search results")
                    font.bold: true
                    font.pixelSize: 22
                }
                Label {
                    Layout.fillWidth: true
                    visible: !(backend.busy && backend.statusCode === "searching") && backend.searchResults.length > 0
                    text: qsTr("%1 of %2 shown").arg(searchPopup.filteredResults.length).arg(backend.searchResults.length)
                    color: win.subtleText
                    font.pixelSize: 14
                }
                Item {
                    Layout.fillWidth: true
                    visible: (backend.busy && backend.statusCode === "searching") || backend.searchResults.length === 0
                }
                ComboBox {
                    id: sourceFilterBox
                    Layout.preferredWidth: 175
                    font.pixelSize: 14
                    popup.font.pixelSize: 15
                    model: [qsTr("All sources"), "JioSaavn", "Spotify", "Deezer", "YouTube Music", "Apple Podcasts"]
                    readonly property var values: ["all", "JioSaavn", "Spotify", "Deezer", "YouTube Music", "Apple Podcasts"]
                    currentIndex: Math.max(0, values.indexOf(searchPopup.sourceFilter))
                    onActivated: function(index) {
                        if (index >= 0) {
                            searchPopup.sourceFilter = values[index]
                            searchListView.currentIndex = 0
                        }
                    }
                }
                ActionButton {
                    text: (backend.busy && backend.statusCode === "searching") ? qsTr("Cancel") : qsTr("Close")
                    onClicked: {
                        if (backend.busy && backend.statusCode === "searching")
                            backend.cancel()
                        searchPopup.close()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: searchHdrCol.implicitHeight + 20
                radius: theme.radius
                color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.03)
                border.color: theme.colors.selection
                border.width: 1

                ColumnLayout {
                    id: searchHdrCol
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        TextField {
                            id: searchAgainField
                            Layout.fillWidth: true
                            enabled: !backend.busy
                            font.pixelSize: 15
                            rightPadding: searchClearBtn.visible ? 34 : 12
                            placeholderText: qsTr("Search music or podcasts…")
                            selectByMouse: true
                            onAccepted: searchPopup.runInlineSearch()
                            Keys.onDownPressed: {
                                if (searchListView.count > 0) {
                                    searchListView.forceActiveFocus()
                                    searchListView.currentIndex = 0
                                }
                            }
                            Rectangle {
                                id: searchClearBtn
                                visible: searchAgainField.text.length > 0 && !backend.busy
                                anchors.right: parent.right
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                width: 24
                                height: 24
                                radius: 12
                                color: searchClearMouse.containsMouse
                                       ? Qt.rgba(0.90, 0.28, 0.28, 0.28)
                                       : Qt.rgba(0.90, 0.28, 0.28, 0.14)
                                Label {
                                    anchors.centerIn: parent
                                    text: "×"
                                    font.pixelSize: 16
                                    font.bold: true
                                    color: theme.colors.red || "#e55353"
                                }
                                MouseArea {
                                    id: searchClearMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        searchAgainField.text = ""
                                        searchAgainField.forceActiveFocus()
                                    }
                                }
                            }
                        }
                        ActionButton {
                            text: qsTr("Search")
                            enabled: !backend.busy && searchAgainField.text.trim().length > 0
                            onClicked: searchPopup.runInlineSearch()
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Repeater {
                            model: [
                                { key: "all", label: qsTr("All") },
                                { key: "track", label: qsTr("Songs") },
                                { key: "album", label: qsTr("Albums") },
                                { key: "playlist", label: qsTr("Playlists") },
                                { key: "podcast", label: qsTr("Podcasts") }
                            ]
                            delegate: ActionButton {
                                required property var modelData
                                readonly property int cnt: searchPopup.countByType(modelData.key)
                                text: cnt > 0 ? (modelData.label + " (" + cnt + ")") : modelData.label
                                highlighted: searchPopup.typeFilter === modelData.key
                                onClicked: {
                                    searchPopup.typeFilter = modelData.key
                                    searchListView.currentIndex = 0
                                }
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: backend.busy && backend.statusCode === "searching"
                Item { Layout.fillHeight: true }
                BusyIndicator {
                    Layout.alignment: Qt.AlignHCenter
                    running: parent.visible
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Searching…")
                    color: win.subtleText
                    font.pixelSize: 15
                }
                Item { Layout.fillHeight: true }
            }

            Label {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !(backend.busy && backend.statusCode === "searching") && backend.searchResults.length === 0
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: qsTr("No results found")
                color: win.subtleText
                font.pixelSize: 16
            }

            Label {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !(backend.busy && backend.statusCode === "searching") && backend.searchResults.length > 0 && searchPopup.filteredResults.length === 0
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: qsTr("No results match this filter")
                color: win.subtleText
                font.pixelSize: 16
            }

            ListView {
                id: searchListView
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !(backend.busy && backend.statusCode === "searching") && searchPopup.filteredResults.length > 0
                clip: true
                spacing: 8
                keyNavigationEnabled: true
                model: searchPopup.filteredResults
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                Keys.onUpPressed: function(event) {
                    if (currentIndex <= 0) {
                        searchAgainField.forceActiveFocus()
                        event.accepted = true
                    } else {
                        decrementCurrentIndex()
                    }
                }
                Keys.onReturnPressed: {
                    if (currentIndex >= 0 && currentIndex < searchPopup.filteredResults.length)
                        searchPopup.openResult(searchPopup.filteredResults[currentIndex])
                }
                Keys.onEnterPressed: {
                    if (currentIndex >= 0 && currentIndex < searchPopup.filteredResults.length)
                        searchPopup.openResult(searchPopup.filteredResults[currentIndex])
                }
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    readonly property bool isSelected: searchPopup.selectedUrl !== "" && modelData.url === searchPopup.selectedUrl
                    readonly property bool isCurrent: searchListView.currentIndex === index
                    width: ListView.view.width - 12
                    height: 68
                    radius: Math.max(4, theme.radius - 2)
                    color: isSelected
                           ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                           : ((srMouse.containsMouse || isCurrent) ? theme.colors.selection : "transparent")
                    border.color: (isSelected || isCurrent) ? theme.accent : theme.colors.selection
                    border.width: (isSelected || isCurrent) ? 2 : 1
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 12
                        spacing: 12
                        Rectangle {
                            implicitWidth: 48
                            implicitHeight: 48
                            radius: 5
                            clip: true
                            color: theme.colors.selection
                            Image {
                                anchors.fill: parent
                                visible: Boolean(modelData.cover)
                                source: modelData.cover || ""
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                            }
                            Label {
                                anchors.centerIn: parent
                                visible: !modelData.cover
                                text: modelData.type === "podcast" ? "🎙" : "♪"
                                color: win.subtleText
                                font.pixelSize: 18
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            Label {
                                Layout.fillWidth: true
                                text: modelData.title || ""
                                font.pixelSize: 16
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: (modelData.subtitle || "") + (modelData.durationText ? (modelData.subtitle ? " · " : "") + modelData.durationText : "")
                                color: win.subtleText
                                font.pixelSize: 14
                                elide: Text.ElideRight
                            }
                        }
                        Rectangle {
                            implicitWidth: typePillLbl.implicitWidth + 16
                            implicitHeight: 26
                            radius: 4
                            color: theme.colors.selection
                            Label {
                                id: typePillLbl
                                anchors.centerIn: parent
                                text: modelData.type === "album"
                                      ? qsTr("Album")
                                      : (modelData.type === "playlist"
                                         ? qsTr("Playlist")
                                         : (modelData.type === "podcast" ? qsTr("Podcast") : qsTr("Song")))
                                color: theme.foreground
                                font.pixelSize: 13
                            }
                        }
                        SourceBadge {
                            visible: Boolean(modelData.source)
                            sourceName: modelData.source || ""
                            is320: Boolean(modelData.jiosaavn_320)
                        }
                        Label {
                            visible: isSelected || srMouse.containsMouse || isCurrent
                            text: isSelected ? ("✓ " + qsTr("Selected")) : (qsTr("Load") + " →")
                            color: theme.accent
                            font.pixelSize: 13
                            font.bold: true
                        }
                    }
                    MouseArea {
                        id: srMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onEntered: searchListView.currentIndex = index
                        onClicked: searchPopup.openResult(modelData)
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Click a result or press ↑/↓ and Enter to load")
                    color: win.subtleText
                    font.pixelSize: 13
                }
                ActionButton {
                    text: (backend.busy && backend.statusCode === "searching") ? qsTr("Cancel") : qsTr("Close")
                    onClicked: {
                        if (backend.busy && backend.statusCode === "searching")
                            backend.cancel()
                        searchPopup.close()
                    }
                }
            }
        }
    }

    Popup {
        id: recentPopup
        objectName: "recentPopup"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        font.pixelSize: 16
        width: Math.min(820, win.width - 40)
        height: Math.min(win.height - 40, Math.max(280, recentCol.implicitHeight + 48))
        Material.theme: theme.light ? Material.Light : Material.Dark
        Material.accent: theme.accent
        Material.background: theme.background
        Material.foreground: theme.foreground
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            id: recentCol
            anchors.fill: parent
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Recent history")
                    font.bold: true
                    font.pixelSize: 22
                }
                ActionButton {
                    text: qsTr("Clear history")
                    visible: backend.recentHistory.length > 0
                    onClicked: backend.clearHistory()
                }
                ActionButton {
                    text: qsTr("Close")
                    onClicked: recentPopup.close()
                }
            }

            Label {
                Layout.fillWidth: true
                Layout.preferredHeight: 120
                visible: backend.recentHistory.length === 0
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: qsTr("No recent playlists or albums yet")
                color: win.subtleText
                font.pixelSize: 15
            }

            ListView {
                id: recentListView
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(440, count * 76)
                visible: backend.recentHistory.length > 0
                clip: true
                spacing: 8
                model: backend.recentHistory
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: Rectangle {
                    required property var modelData
                    width: ListView.view.width - 12
                    height: 68
                    radius: Math.max(4, theme.radius - 2)
                    color: recMouse.containsMouse ? theme.colors.selection : "transparent"
                    border.color: recMouse.containsMouse ? theme.accent : theme.colors.selection
                    border.width: recMouse.containsMouse ? 2 : 1
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 12
                        Rectangle {
                            implicitWidth: 48
                            implicitHeight: 48
                            radius: 5
                            clip: true
                            color: theme.colors.selection
                            Image {
                                anchors.fill: parent
                                visible: Boolean(modelData.cover)
                                source: modelData.cover || ""
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                            }
                            Label {
                                anchors.centerIn: parent
                                visible: !modelData.cover
                                text: modelData.type === "podcast" ? "🎙" : "♪"
                                color: win.subtleText
                                font.pixelSize: 18
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            Label {
                                Layout.fillWidth: true
                                text: modelData.title || ""
                                font.pixelSize: 16
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: {
                                    var parts = []
                                    if (modelData.subtitle) parts.push(modelData.subtitle)
                                    if (modelData.trackCount > 0) parts.push(qsTr("%1 tracks").arg(modelData.trackCount))
                                    return parts.join(" · ")
                                }
                                color: win.subtleText
                                font.pixelSize: 14
                                elide: Text.ElideRight
                            }
                        }
                        Rectangle {
                            z: 2
                            implicitWidth: 26
                            implicitHeight: 26
                            radius: 13
                            color: recDelMouse.containsMouse ? Qt.rgba(0.90, 0.28, 0.28, 0.28) : "transparent"
                            Label {
                                anchors.centerIn: parent
                                text: "×"
                                font.pixelSize: 16
                                font.bold: true
                                color: recDelMouse.containsMouse ? (theme.colors.red || "#e55353") : win.subtleText
                            }
                            MouseArea {
                                id: recDelMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.removeHistoryItem(modelData.url || "")
                            }
                        }
                    }
                    MouseArea {
                        id: recMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            recentPopup.close()
                            backend.playlistUrl = modelData.url || ""
                            backend.fetchPlaylist()
                        }
                    }
                }
            }
        }
    }

    Popup {
        id: closeConfirmPopup
        objectName: "closeConfirmPopup"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        font.pixelSize: 16
        width: Math.min(540, win.width - 40)
        height: closeCol.implicitHeight + 48
        Material.theme: theme.light ? Material.Light : Material.Dark
        Material.accent: theme.accent
        Material.background: theme.background
        Material.foreground: theme.foreground
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            id: closeCol
            anchors.fill: parent
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Task in progress")
                    font.bold: true
                    font.pixelSize: 21
                }
                ActionButton {
                    text: qsTr("Keep open")
                    onClicked: closeConfirmPopup.close()
                }
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Choose how to handle the running task:")
                color: win.subtleText
                font.pixelSize: 14
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: bgChoiceRow.implicitHeight + 20
                radius: Math.max(4, theme.radius - 2)
                color: bgChoiceMouse.containsMouse
                       ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.20)
                       : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.10)
                border.color: theme.accent
                border.width: bgChoiceMouse.containsMouse ? 2 : 1
                RowLayout {
                    id: bgChoiceRow
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 10
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            text: qsTr("Finish in background")
                            font.bold: true
                            font.pixelSize: 15
                            color: theme.accent
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: qsTr("Hide the window, finish the task, and notify when done")
                            color: win.subtleText
                            font.pixelSize: 13
                        }
                    }
                    Label {
                        text: "→"
                        font.bold: true
                        font.pixelSize: 16
                        color: theme.accent
                    }
                }
                MouseArea {
                    id: bgChoiceMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        closeConfirmPopup.close()
                        backend.finishInBackground = true
                        win.hide()
                    }
                }
            }

            Rectangle {
                visible: backend.statusCode === "downloading"
                Layout.fillWidth: true
                implicitHeight: pauseChoiceRow.implicitHeight + 20
                radius: Math.max(4, theme.radius - 2)
                color: pauseChoiceMouse.containsMouse ? theme.colors.selection : "transparent"
                border.color: pauseChoiceMouse.containsMouse ? theme.accent : theme.colors.selection
                border.width: pauseChoiceMouse.containsMouse ? 2 : 1
                RowLayout {
                    id: pauseChoiceRow
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 10
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            text: qsTr("Pause & quit")
                            font.bold: true
                            font.pixelSize: 15
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: qsTr("Save remaining tracks and resume next time")
                            color: win.subtleText
                            font.pixelSize: 13
                        }
                    }
                    Label {
                        text: "→"
                        font.bold: true
                        font.pixelSize: 16
                        color: pauseChoiceMouse.containsMouse ? theme.accent : win.subtleText
                    }
                }
                MouseArea {
                    id: pauseChoiceMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        closeConfirmPopup.close()
                        backend.pauseDownload()
                        win.forceClose = true
                        Qt.quit()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: stopChoiceRow.implicitHeight + 20
                radius: Math.max(4, theme.radius - 2)
                color: stopChoiceMouse.containsMouse ? Qt.rgba(0.90, 0.28, 0.28, 0.16) : "transparent"
                border.color: stopChoiceMouse.containsMouse ? (theme.colors.red || "#e55353") : theme.colors.selection
                border.width: stopChoiceMouse.containsMouse ? 2 : 1
                RowLayout {
                    id: stopChoiceRow
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 10
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            text: qsTr("Stop & quit")
                            font.bold: true
                            font.pixelSize: 15
                            color: stopChoiceMouse.containsMouse ? (theme.colors.red || theme.foreground) : theme.foreground
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: qsTr("Cancel the task now and clean up partial files")
                            color: win.subtleText
                            font.pixelSize: 13
                        }
                    }
                    Label {
                        text: "→"
                        font.bold: true
                        font.pixelSize: 16
                        color: stopChoiceMouse.containsMouse ? (theme.colors.red || "#e55353") : win.subtleText
                    }
                }
                MouseArea {
                    id: stopChoiceMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        closeConfirmPopup.close()
                        backend.cancel()
                        win.forceClose = true
                        Qt.quit()
                    }
                }
            }
        }
    }
}
