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

import ".."
import "../home"
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Floating glass queue card. Lives outside the backdrop it blurs, same as the player pill.
Item {
    id: root

    required property Item backdrop
    property bool backdropLive: false
    property bool open: false
    property color accentColor: "#f0eee7"
    property color inkColor: "#0b0d0a"
    // Off under fullscreen: two 400 MB decoders for one visible cover is a bit much.
    property bool motionArtwork: true
    readonly property alias motionTarget: queueHero.motionTarget

    // Lyrics swap in over the queue list; the hero and header stay put.
    property bool lyricsMode: false
    property real lyricsReveal: lyricsMode ? 1 : 0
    Behavior on lyricsReveal {
        NumberAnimation { duration: 320; easing.type: Easing.OutCubic }
    }

    signal closeRequested()

    // 0 hidden, 1 shown. Drives the slide and the row cascade.
    property real reveal: open ? 1 : 0
    Behavior on reveal {
        NumberAnimation { duration: 340; easing.type: Easing.OutCubic }
    }

    readonly property color primaryText: "#f5f3ee"
    readonly property color secondaryText: "#b4b8b1"
    readonly property color mutedText: "#858a82"
    readonly property real radius: 22
    readonly property var queue: OrchardPlayback.queue || []
    readonly property bool liveDj: OrchardPlayback.djSessionActive && !OrchardPlayback.djSessionFrozen
    // Continuous lists played songs, the current song and the queue as one list.
    readonly property bool continuous: OrchardPlayback.queueLayout === "continuous"
    readonly property real queueSeconds: {
        let total = 0;
        for (let i = 0; i < root.queue.length; ++i)
            total += root.seconds(root.queue[i]);
        return total;
    }

    function tint(color, alpha) {
        return Qt.rgba(color.r, color.g, color.b, alpha);
    }

    function seconds(track) {
        if (!track)
            return 0;
        const direct = Number(track.durationSeconds || 0);
        if (direct > 0)
            return direct;
        const parts = String(track.duration || "").split(":");
        let result = 0;
        for (let i = 0; i < parts.length; ++i) {
            const n = parseInt(parts[i], 10);
            if (!Number.isFinite(n))
                return 0;
            result = result * 60 + n;
        }
        return result;
    }

    function clock(value) {
        if (!Number.isFinite(value) || value <= 0)
            return "";
        const total = Math.floor(value);
        const minutes = Math.floor(total / 60);
        return minutes + ":" + String(total % 60).padStart(2, "0");
    }

    function lengthLabel(value) {
        const minutes = Math.round(value / 60);
        if (minutes < 60)
            return qsTr("%1 min").arg(minutes);
        return qsTr("%1 hr %2 min").arg(Math.floor(minutes / 60)).arg(minutes % 60);
    }

    visible: reveal > 0.001
    opacity: Math.min(1, reveal * 1.4)
    transform: Translate { x: (1 - root.reveal) * (root.width * 0.35 + 24) }
    Keys.onEscapePressed: root.closeRequested()

    component Actions: RowLayout {
        id: actions
        objectName: "queueActions"
        required property Item panel
        required property int locked
        spacing: 6

        Text {
            Layout.minimumWidth: 0
            Layout.fillWidth: true
            visible: !OrchardPlayback.djMixesAvailable && (!actions.panel.continuous || Boolean(OrchardPlayback.mixLabel))
            text: OrchardPlayback.mixLabel || qsTr("UP NEXT")
            elide: Text.ElideRight
            color: OrchardPlayback.mixLabel ? actions.panel.accentColor : actions.panel.mutedText
            font.pixelSize: 10
            font.bold: true
            font.letterSpacing: 0.9
        }
        QueueBestMixButton {
            panel: actions.panel
            count: actions.panel.queue.length
            Layout.minimumWidth: 0
            Layout.maximumWidth: Math.max(0, actions.width - clearBtn.implicitWidth
                - (visualizer.visible ? visualizer.implicitWidth : 0) - 3 * actions.spacing)
        }
        Item { Layout.fillWidth: true; Layout.minimumWidth: 0; visible: Boolean(OrchardPlayback.djMixesAvailable) }

        QueueMixPreview.VisualizerToggle {
            id: visualizer
            panel: actions.panel
            compact: actions.width < 350
        }

        Button {
            id: clearBtn
            objectName: "clearQueue"
            text: qsTr("Clear")
            enabled: actions.panel.queue.length > actions.locked
            implicitHeight: 28
            leftPadding: 10
            rightPadding: 10
            onClicked: OrchardPlayback.clearQueue()
            background: Rectangle {
                radius: height / 2
                color: clearBtn.down ? "#26ffffff" : clearBtn.hovered || clearBtn.activeFocus ? "#1affffff" : "transparent"
                border.color: clearBtn.activeFocus ? actions.panel.accentColor : "transparent"
            }
            contentItem: Text {
                text: clearBtn.text
                color: !clearBtn.enabled ? "#55ffffff" : clearBtn.hovered ? actions.panel.primaryText : actions.panel.secondaryText
                font.pixelSize: 11
                font.bold: true
                verticalAlignment: Text.AlignVCenter
            }
        }
    }

    component IconButton: Button {
        id: iconButton
        property string glyph
        property color glyphColor: root.secondaryText
        implicitWidth: 30
        implicitHeight: 30
        background: Rectangle {
            radius: height / 2
            color: iconButton.down ? "#26ffffff" : iconButton.hovered || iconButton.activeFocus ? "#1affffff" : "transparent"
            border.color: iconButton.activeFocus ? root.accentColor : "transparent"
            Behavior on color { ColorAnimation { duration: 120 } }
        }
        contentItem: Item {
            LucideIcon {
                anchors.centerIn: parent
                width: 16
                height: 16
                name: iconButton.glyph
                color: iconButton.hovered ? root.primaryText : iconButton.glyphColor
            }
        }
    }

    // A painted card is not a bouncer: explicitly stop input passing through.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        onWheel: function(wheel) { wheel.accepted = true; }
    }

    Glass {
        id: glass
        anchors.fill: parent
        backdrop: root.backdrop
        radius: root.radius
        live: root.backdropLive && root.visible
        shadowOpacity: 0.16
        shadowSpread: 18
        shadowOffsetY: 10
    }

    // Ink wash for legibility, plus an accent glow bleeding in from the top.
    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: root.tint(root.inkColor, 0.6)
        border.color: "#26ffffff"
        border.width: 1
    }

    Rectangle {
        anchors.fill: parent
        radius: root.radius
        gradient: Gradient {
            GradientStop { position: 0; color: root.tint(root.accentColor, 0.16) }
            GradientStop { position: 0.4; color: "transparent" }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1

                Text {
                    text: root.lyricsMode ? qsTr("Lyrics") : qsTr("Queue")
                    color: root.primaryText
                    font.pixelSize: 20
                    font.bold: true
                    font.letterSpacing: -0.4
                }

                Text {
                    Layout.fillWidth: true
                    text: root.lyricsMode
                          ? (OrchardLyrics.status === "ready"
                             ? (OrchardLyrics.mode === "synced" ? qsTr("Synced to the music") : qsTr("Not time-synced"))
                             : OrchardLyrics.status === "loading" ? qsTr("Looking around…") : qsTr("Nothing to sing along to"))
                          : root.liveDj && !root.queue.length ? qsTr("Early beatmatches only")
                          : root.queue.length === 0 ? qsTr("Nothing lined up")
                          : root.queueSeconds > 0
                          ? qsTr("%n song(s) · %1", "", root.queue.length).arg(root.lengthLabel(root.queueSeconds))
                          : qsTr("%n song(s)", "", root.queue.length)
                    color: root.mutedText
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }

            LyricsSourceButton {
                available: root.open && root.lyricsMode
                below: true
                implicitWidth: 30
                implicitHeight: 30
                glyphSize: 16
                accentColor: root.accentColor
                primaryText: root.primaryText
                secondaryText: root.secondaryText
            }

            SleepTimerButton {
                accentColor: root.accentColor
                primaryText: root.primaryText
                secondaryText: root.secondaryText
                mutedText: root.mutedText
            }

            // Karaoke mode. Singing along is optional; the neighbours may disagree.
            IconButton {
                objectName: "lyricsToggle"
                glyph: root.lyricsMode ? "list-music" : "mic-vocal"
                glyphColor: root.lyricsMode ? root.accentColor : root.secondaryText
                Accessible.name: root.lyricsMode ? qsTr("Show queue") : qsTr("Show lyrics")
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: Accessible.name
                onClicked: root.lyricsMode = !root.lyricsMode
            }
        }

        QueueHero { id: queueHero; panel: root; visible: !root.continuous }

        // Queue and lyrics share this slot and cross-fade on the header toggle.
        Item {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.fillHeight: true

            ColumnLayout {
                anchors.fill: parent
                spacing: 12
                visible: root.lyricsReveal < 0.999
                opacity: 1 - root.lyricsReveal
                enabled: !root.lyricsMode
                transform: Translate { x: -18 * root.lyricsReveal }

                Actions {
                    panel: root
                    locked: queueList.locked
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.topMargin: 2
                }

                Text {
                    objectName: "queueDjStatus"
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.liveDj ? OrchardPlayback.djSearchStatus || qsTr("Looking for an early beatmatch…")
                                      : OrchardPlayback.bestMix.error
                    color: root.liveDj ? root.accentColor : "#e8c29b"
                    font.pixelSize: root.liveDj ? 12 : 11
                    font.weight: root.liveDj ? Font.DemiBold : Font.Normal
                    wrapMode: Text.Wrap
                }

                QueueMixPreview {
                    panel: root
                    showTime: true
                    Layout.minimumWidth: 0
                    Layout.fillWidth: true
                }

                QueueErrorBanner {}

                QueueList {
                    id: queueList
                    objectName: "queueList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.leftMargin: -6
                    Layout.rightMargin: -6
                    upcoming: root.queue
                    continuous: root.continuous
                    accentColor: root.accentColor
                    mutedText: root.mutedText
                    rowHeight: 56
                    spacing: 2
                    delegate: QueueRow { panel: root; queueView: queueList }
                    QueueEmptyState { panel: root; visible: !root.liveDj && queueList.count === 0 }
                }
            }

            LyricsView {
                objectName: "queueLyrics"
                anchors.fill: parent
                visible: root.lyricsReveal > 0.001
                opacity: root.lyricsReveal
                transform: Translate { x: 18 * (1 - root.lyricsReveal) }
                accentColor: root.accentColor
                primaryText: root.primaryText
                mutedText: root.mutedText
            }
        }

        QueueAutoplayCard { panel: root }
    }
}
