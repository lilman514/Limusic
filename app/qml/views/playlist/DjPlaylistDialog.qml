/*
 * Copyright (C) 2026 SFG545
 *
 * This file is part of Orchard.
 *
 * Orchard is free software: you can redistribute it and/or modify it under the
 * terms of the GNU Affero General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option) any
 * later version.
 *
 * Orchard is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
 * PARTICULAR PURPOSE. See the GNU Affero General Public License for more
 * details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with Orchard. If not, see <https://www.gnu.org/licenses/>.
 */
pragma ComponentBehavior: Bound
import Orchard
import "../../components"
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts

Popup {
    id: root
    property var tracks: []
    property bool singleSong: false
    property string sourceName: ""
    property var genres: []
    property bool discover: true
    property string page: "new"
    property string message: ""
    property string confirming: ""
    property string exportId: ""
    property string exportTitle: ""
    property var imported: ({})
    readonly property bool session: Boolean(OrchardPlayback.djSessionActive)
    readonly property bool livePage: page === "session" && session && !OrchardPlayback.djSessionFrozen
    readonly property bool busy: OrchardLibrary.mixBusy
    readonly property bool reviewing: page === "new" && OrchardLibrary.mixPreview.length > 0
    readonly property var rows: page === "import" ? imported.tracks || []
        : page === "session" && session ? OrchardPlayback.djSessionTracks : reviewing ? OrchardLibrary.mixPreview : []
    readonly property int ready: reviewing ? OrchardLibrary.mixReady : 0
    property bool showPool: false
    onReviewingChanged: if (!reviewing) showPool = false
    readonly property color accent: OrchardAppearance.accent
    readonly property bool offline: OrchardNetwork.offline
    readonly property bool canPlay: !offline && !OrchardPlayback.crossfadeActive
        && (typeof OrchardConnect === "undefined" || !OrchardConnect.controlling)
    function showPage(key) {
        if (page === "new") OrchardLibrary.cancelMix()
        confirming = ""
        imported = ({})
        message = ""
        page = key
    }
    function play(items, fixed) {
        if (fixed ? items.length && OrchardPlayback.startDjSession(items, false, true) : OrchardLibrary.startDjPreview()) close()
        else message = (!fixed && OrchardLibrary.mixStatus) || qsTr("Couldn’t start this set. Check your connection and playback device.")
    }
    function findSongs() {
        message = ""
        OrchardLibrary.previewMix(tracks, genres, 40, discover, singleSong)
    }
    function save() {
        if (OrchardLibrary.saveDjSet(nameField.text.trim(), rows)) {
            showPage("saved")
            message = qsTr("Saved on this device.")
        } else message = qsTr("Couldn’t save this set. Check your profile and available space.")
    }
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(530, parent.width - 28)
    height: Math.min(parent.height - 26, page === "new" && !reviewing ? 480
                     : page === "saved" ? 458 : Math.min(594, 347 + rows.length * 50))
    padding: 22
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    onOpened: {
        OrchardLibrary.cancelMix()
        if (singleSong && !offline) findSongs()
        nameField.text = qsTr("Auto Mix set · %1").arg(Qt.formatDateTime(new Date(), "MMM d, hh:mm"))
    }
    onClosed: { OrchardLibrary.cancelMix(); destroy() }
    onSessionChanged: if (!session && page === "session") showPage("saved")
    Overlay.modal: Rectangle { color: "#89000000" }
    background: PopupSurface { radius: 21 }
    component Caption: Text {
        color: "#c0c5c1"
        textFormat: Text.PlainText
        font.pixelSize: 13
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    component Choice: Button {
        id: choice
        property bool chosen: false
        property bool primary: false
        implicitHeight: primary ? 38 : 33
        implicitWidth: label.implicitWidth + (primary ? 30 : 20)
        horizontalPadding: 10
        opacity: enabled ? 1 : 0.4
        hoverEnabled: true
        contentItem: Caption {
            id: label
            text: choice.text
            color: choice.primary ? "#101512" : choice.chosen ? root.accent : "#f2f3f1"
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
        }
        background: Rectangle {
            radius: 9
            color: choice.primary ? root.accent : choice.chosen ? Qt.alpha(root.accent, 0.18)
                 : choice.down ? "#40ffffff" : choice.hovered ? "#28ffffff" : "#11ffffff"
            border.color: choice.visualFocus ? "white" : choice.chosen ? Qt.alpha(root.accent, 0.3) : "transparent"
            Behavior on color { ColorAnimation { duration: 120 } }
        }
    }
    Dialogs.FileDialog {
        id: exportFile
        title: qsTr("Export Auto Mix set")
        fileMode: Dialogs.FileDialog.SaveFile
        nameFilters: [qsTr("Limusic set (*.limix)")]
        defaultSuffix: "limix"
        onAccepted: {
            const result = LimusicSetFiles.write(selectedFile, root.exportTitle, OrchardLibrary.djSetTracks(root.exportId))
            root.message = result.error || qsTr("Exported %1 tracks · %2 KB").arg(result.count).arg(Math.ceil(result.bytes / 1000))
        }
    }
    Dialogs.FileDialog {
        id: importFile
        title: qsTr("Import Auto Mix set")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [qsTr("Limusic set (*.limix)")]
        onAccepted: {
            const result = LimusicSetFiles.read(selectedFile)
            if (result.error) { root.message = result.error; return }
            root.showPage("import")
            root.imported = result
            nameField.text = result.title
        }
    }
    contentItem: ColumnLayout {
        spacing: 13
        RowLayout {
            Layout.fillWidth: true
            Row {
                spacing: 3
                Layout.preferredHeight: 28
                Layout.rightMargin: 5
                Repeater {
                    model: [12, 22, 16, 26, 13]
                    Rectangle {
                        id: meter
                        required property int index
                        required property int modelData
                        width: 4
                        radius: 2
                        color: root.accent
                        anchors.verticalCenter: parent.verticalCenter
                        height: modelData
                        SequentialAnimation on height {
                            running: root.visible && (root.busy || root.page === "session")
                            loops: Animation.Infinite
                            NumberAnimation { to: 7; duration: 210 + meter.index * 60; easing.type: Easing.InOutSine }
                            NumberAnimation { to: meter.modelData; duration: 350 - meter.index * 40; easing.type: Easing.InOutSine }
                            onStopped: meter.height = meter.modelData
                        }
                    }
                }
            }
            Caption {
                Layout.fillWidth: true
                text: qsTr("Auto Mix session")
                color: "white"
                font.pixelSize: 26
                font.letterSpacing: -0.8
                font.weight: Font.DemiBold
            }
            Choice {
                text: "×"
                Accessible.name: qsTr("Close Auto Mix session panel")
                implicitWidth: 33
                onClicked: root.close()
            }
        }
        RowLayout {
            spacing: 6
            Choice {
                text: qsTr("New set")
                chosen: root.page === "new"
                onClicked: if (!chosen) root.showPage("new")
            }
            Choice {
                visible: root.session
                text: qsTr("Playing")
                chosen: root.page === "session"
                onClicked: if (!chosen) root.showPage("session")
            }
            Choice {
                objectName: "savedDjSets"
                text: qsTr("Saved sets")
                chosen: root.page === "saved" || root.page === "import"
                onClicked: root.showPage("saved")
            }
        }
        Caption {
            objectName: "djPreviewSummary"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            maximumLineCount: 4
            text: root.page === "saved" ? qsTr("Stored on this device. Share a .limix file with song references and order. Audio stays with the music service.")
                : root.page === "import" ? qsTr("Review %1 songs before saving this set locally.").arg(root.rows.length)
                : root.page === "session" ? qsTr("%1 songs · Save the played tracks and current queue in order.").arg(root.rows.length)
                : root.reviewing && root.showPool ? qsTr("Suggestions · Auto Mix checks these as the queue grows.")
                : root.reviewing && OrchardLibrary.mixStems ? (root.ready ? qsTr("Stem mix ready · Auto Mix keeps looking for the next song") : qsTr("Starting song · No stem mix ready yet"))
                : root.reviewing ? (root.ready ? qsTr("%1 verified up next · Searching continues during playback").arg(root.ready) : qsTr("Starting song · No verified transition yet"))
                : root.singleSong ? qsTr("Start with %1. Find more songs with a similar sound.").arg(root.sourceName)
                : root.tracks.length ? qsTr("Find songs that fit %1. Your likes help narrow the picks.").arg(root.sourceName)
                : qsTr("Start with your liked songs. Auto Mix checks how each song fits the next.")
        }
        Flickable {
            visible: root.page === "new" && !root.reviewing && !root.busy
            Layout.fillHeight: true
            Layout.fillWidth: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentHeight: options.height
            contentWidth: width
            ScrollBar.vertical: ScrollBar {}
            Column {
                id: options
                width: parent.width - 12
                spacing: 12
                Caption { text: qsTr("Narrow by genre · optional, up to three"); color: "white"; font.weight: Font.DemiBold }
                Flow {
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: ["House", "Techno", "Trance", "Drum & bass", "Disco",
                                "Hip-hop", "R&B", "Pop", "Rock", "Reggaeton", "Nightcore", "Hardstyle"]
                        Choice {
                            required property string modelData
                            text: modelData
                            chosen: root.genres.includes(modelData)
                            Accessible.checkable: true
                            Accessible.checked: chosen
                            enabled: chosen || root.genres.length < 3
                            onClicked: root.genres = chosen ? root.genres.filter(g => g !== modelData)
                                                           : root.genres.concat([modelData])
                        }
                    }
                }
                Switch {
                    id: suggestions
                    width: parent.width
                    height: 38
                    text: qsTr("Include YouTube Music suggestions")
                    checked: root.discover
                    onToggled: root.discover = checked
                    contentItem: Caption {
                        text: suggestions.text
                        color: "white"
                        font.weight: Font.DemiBold
                        rightPadding: 54
                    }
                    indicator: Rectangle {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: 40
                        height: 22
                        radius: 11
                        color: suggestions.checked ? root.accent : "#4b534d"
                        border.color: suggestions.visualFocus ? "white" : "transparent"
                        Rectangle {
                            width: 16
                            height: 16
                            radius: 8
                            x: suggestions.checked ? 21 : 3
                            y: 3
                            color: suggestions.checked ? "#121813" : "#e4ece4"
                            Behavior on x { NumberAnimation { duration: 145; easing.type: Easing.OutCubic } }
                        }
                    }
                    background: Item {}
                }
                Caption {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    text: qsTr("Auto Mix stays on throughout the set. You can save it here later without creating a YouTube playlist.")
                }
            }
        }
        BusyIndicator { visible: root.busy; running: visible; Layout.alignment: Qt.AlignCenter; Layout.fillHeight: true }
        TextField {
            id: nameField
            objectName: "djSetName"
            visible: root.page === "import" || root.page === "session"
            Layout.fillWidth: true
            implicitHeight: 39
            leftPadding: 12
            color: "white"
            maximumLength: 150
            selectByMouse: true
            placeholderText: qsTr("Set name")
            placeholderTextColor: "#9da7a1"
            Accessible.name: placeholderText
            background: Rectangle { radius: 10; color: "#18ffffff"; border.color: nameField.activeFocus ? root.accent : "#35ffffff" }
        }
        ListView {
            id: songs
            objectName: "djPreviewSongs"
            visible: root.reviewing || root.page === "session" || root.page === "import"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: !root.reviewing ? root.rows : root.showPool ? root.rows.slice(root.ready + 1) : root.rows.slice(0, root.ready + 1)
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                id: song
                required property int index
                required property var modelData
                readonly property int rowIndex: root.showPool && root.reviewing ? index + root.ready + 1 : index
                readonly property bool pinned: root.reviewing && root.singleSong && rowIndex === 0
                width: songs.width - 12
                height: 50
                spacing: 10
                Caption { visible: !root.reviewing; text: String(song.index + 1); Layout.preferredWidth: 32 }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Caption {
                        Layout.fillWidth: true
                        text: song.modelData.title || song.modelData.id
                        color: "white"
                        font.weight: Font.DemiBold
                    }
                    Caption { Layout.fillWidth: true; text: song.modelData.artist || ""; font.pixelSize: 12 }
                }
                Caption {
                    font.pixelSize: 11
                    color: root.accent
                    Layout.maximumWidth: Math.min(168, song.width * 0.38)
                    text: root.reviewing && !root.showPool ? (!song.index ? qsTr("First song")
                        : song.modelData.djPreviewRemix ? qsTr("Stem mix ready") : qsTr("Beatmatched"))
                        : song.modelData.djReason || (song.modelData.djLiked ? qsTr("Liked")
                        : song.modelData.djSource === "suggestion" ? qsTr("Suggested")
                        : song.modelData.djSource === "playlist" ? qsTr("Playlist") : "")
                }
                Choice {
                    objectName: "removeDjPick"
                    visible: root.reviewing && !song.pinned
                    text: "×"
                    Accessible.name: qsTr("Remove %1").arg(song.modelData.title)
                    enabled: !song.pinned && root.rows.length > 2
                    onClicked: OrchardLibrary.removeMixTrack(song.rowIndex)
                }
            }
        }
        ListView {
            id: shelf
            visible: root.page === "saved"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: visible ? OrchardLibrary.savedDjSets : []
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            Caption {
                anchors.centerIn: parent
                text: qsTr("Save a session or import a .limix file.")
                visible: shelf.count === 0
            }
            delegate: RowLayout {
                id: saved
                required property var modelData
                readonly property bool confirm: root.confirming === modelData.id
                width: shelf.width - 12
                height: 60
                spacing: 6
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Caption {
                        Layout.fillWidth: true
                        color: "white"
                        font.weight: Font.DemiBold
                        text: saved.modelData.title
                    }
                    Caption {
                        Layout.fillWidth: true
                        text: saved.confirm ? qsTr("Remove from this device?")
                             : saved.modelData.count === 1 ? qsTr("1 song") : qsTr("%1 songs").arg(saved.modelData.count)
                        font.pixelSize: 12
                    }
                }
                Choice {
                    visible: !saved.confirm
                    text: qsTr("Play")
                    chosen: true
                    enabled: root.canPlay
                    onClicked: root.play(OrchardLibrary.djSetTracks(saved.modelData.id), true)
                }
                Choice {
                    text: saved.confirm ? qsTr("Keep") : qsTr("Export")
                    onClicked: {
                        if (saved.confirm) { root.confirming = ""; return }
                        root.exportTitle = saved.modelData.title
                        root.exportId = saved.modelData.id
                        exportFile.open()
                    }
                }
                Choice {
                    text: saved.confirm ? qsTr("Delete") : "×"
                    Accessible.name: qsTr("Remove %1").arg(saved.modelData.title)
                    onClicked: {
                        if (!saved.confirm) { root.confirming = saved.modelData.id; return }
                        const id = root.confirming
                        root.confirming = ""
                        root.message = OrchardLibrary.deleteDjSet(id) ? qsTr("Set removed.") : qsTr("Couldn’t delete this set.")
                    }
                }
            }
        }
        Caption {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            visible: text.length > 0
            objectName: "djPlayNotice"
            color: root.livePage && !root.message ? root.accent : "#c0c5c1"
            text: root.message || (root.page === "new" ? OrchardLibrary.mixStatus : "")
                || (root.livePage ? OrchardPlayback.djSearchStatus || qsTr("Looking for an early beatmatch…")
                : root.offline ? qsTr("Connect to play YouTube Music tracks.")
                : !root.canPlay ? qsTr("Start a set on this device once the current transition finishes.")
                : root.reviewing && root.ready ? (OrchardLibrary.mixStems ? qsTr("Auto Mix adds each song only after its stem mix is ready. It keeps refining the transition during playback.") : qsTr("Beatmatches only. Install the local stem model to prepare stem mixes."))
                : root.reviewing ? (OrchardLibrary.mixStems ? qsTr("Up Next will start empty. Auto Mix may download audio while searching. Playback stops if no stem mix is ready in time.") : qsTr("Up Next will start empty. Beatmatches only. Auto Mix may download audio while searching.")) : "")
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Choice {
                visible: root.reviewing || root.page === "import"
                objectName: "djFilters"
                text: root.reviewing ? qsTr("Filters") : qsTr("Back")
                onClicked: root.showPage(root.page === "import" ? "saved" : "new")
            }
            Choice {
                visible: root.reviewing && (root.showPool || root.rows.length > root.ready + 1)
                text: root.showPool ? qsTr("Opening") : qsTr("Suggestions (%1)").arg(root.rows.length - root.ready - 1)
                onClicked: root.showPool = !root.showPool
            }
            Choice {
                visible: root.page === "session"
                text: qsTr("End session")
                onClicked: { OrchardPlayback.stopDjSession(); root.close() }
            }
            Item { Layout.fillWidth: true }
            Choice {
                objectName: "previewDjMix"
                visible: root.page === "new" && !root.busy && !root.reviewing
                primary: true
                enabled: !root.offline
                text: qsTr("Find songs")
                onClicked: root.findSongs()
            }
            Choice {
                objectName: "confirmDjMix"
                visible: root.reviewing
                primary: true
                text: root.ready ? qsTr("Start Auto Mix session") : qsTr("Play while searching")
                enabled: root.rows.length >= 2 && root.canPlay
                onClicked: root.play(root.rows, false)
            }
            Choice {
                objectName: "saveDjSet"
                visible: root.page === "session" || root.page === "import"
                primary: true
                text: qsTr("Save on this device")
                enabled: nameField.text.trim().length > 0 && root.rows.length > 0
                onClicked: root.save()
            }
            Choice {
                objectName: "importDjSet"
                visible: root.page === "saved"
                text: qsTr("Import .limix")
                primary: true
                onClicked: importFile.open()
            }
        }
    }
}
