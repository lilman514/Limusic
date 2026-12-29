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
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Queue list with queue actions.
ColumnLayout {
    id: pane

    property var queueItems: [
        { title: "Midnight City", artist: "M83", duration: "4:03" },
        { title: "Intro", artist: "The xx", duration: "2:07" },
        { title: "Genesis", artist: "Grimes", duration: "4:15" }
    ]
    property bool continuous: false
    property bool autoplayEnabled: true
    readonly property bool liveDj: OrchardPlayback.djSessionActive && !OrchardPlayback.djSessionFrozen
    property real paneSwap: 1
    property color accentColor: "#f0eee7"
    property color primaryText: "#f7f5f0"
    property color secondaryText: "#c3c6bf"
    property color mutedText: "#8d928a"
    readonly property var queue: queueItems
    property alias list: upNext
    property alias clearButton: clearButton

    spacing: 14

    Text {
        Layout.fillWidth: true
        text: pane.continuous ? qsTr("Queue") : qsTr("Up next")
        elide: Text.ElideRight
        color: pane.primaryText
        font.pixelSize: 28
        font.weight: Font.Bold
        font.letterSpacing: -0.6
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        QueueBestMixButton {
            panel: pane
            count: pane.queueItems.length
            Layout.maximumWidth: Math.max(0, pane.width - clearButton.implicitWidth
                - (visualizer.visible ? visualizer.implicitWidth : 0) - 24)
        }

        Text {
            objectName: "queueMixTime"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: OrchardPlayback.mixLabel || ""
            elide: Text.ElideRight
            color: pane.accentColor
            font.pixelSize: 12
            font.weight: Font.DemiBold
            font.features: { "tnum": 1 }
        }

        QueueMixPreview.VisualizerToggle {
            id: visualizer
            panel: pane
            compact: pane.width < 430
        }

        Button {
            id: clearButton
            objectName: "clearFullscreenQueue"
            text: qsTr("Clear")
            enabled: pane.queueItems.length > upNext.locked
            implicitHeight: 28
            leftPadding: 10
            rightPadding: 10
            Accessible.name: qsTr("Clear queue")

            background: Rectangle {
                radius: height / 2
                color: clearButton.down ? "#26ffffff" : clearButton.hovered ? "#1affffff" : "transparent"
                border.color: clearButton.activeFocus ? pane.accentColor : "transparent"
            }

            contentItem: Text {
                text: clearButton.text
                color: clearButton.hovered ? pane.primaryText : pane.secondaryText
                opacity: clearButton.enabled ? 1 : 0.45
                font.pixelSize: 11
                font.bold: true
                verticalAlignment: Text.AlignVCenter
            }
        }
    }

    Text {
        objectName: "queueDjStatus"
        Layout.fillWidth: true
        visible: text.length > 0
        text: pane.liveDj ? OrchardPlayback.djSearchStatus || qsTr("Looking for an early beatmatch…")
                          : OrchardPlayback.bestMix.error
        color: pane.liveDj ? pane.accentColor : "#e8c29b"
        font.pixelSize: pane.liveDj ? 13 : 11
        font.weight: pane.liveDj ? Font.DemiBold : Font.Normal
        wrapMode: Text.Wrap
    }

    Loader {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        active: !OrchardConnect.controlling && (OrchardPlayback.djSessionActive
                ? Boolean(OrchardPlayback.renderedMix) : Boolean(OrchardPlayback.djMixesAvailable))
        visible: active
        sourceComponent: QueueMixPreview { panel: pane }
    }

    QueueList {
        id: upNext
        objectName: "fullscreenQueueList"
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 4
        upcoming: pane.queueItems
        continuous: pane.continuous
        accentColor: pane.accentColor
        mutedText: pane.mutedText

        delegate: QueueSlot {
            id: entry
            queueView: upNext

            FullscreenQueueRow {
                anchors.fill: parent
                track: entry.modelData
                rowIndex: entry.index
                paneSwap: pane.paneSwap
                accentColor: pane.accentColor
                primaryText: pane.primaryText
                mutedText: pane.mutedText
                mixingIn: entry.mixingIn
                enabled: !entry.current && !entry.mixingIn
                removeButton.visible: entry.queueIndex >= upNext.locked
                onClicked: entry.playEntry()
                removeButton.onClicked: OrchardPlayback.removeFromQueue(entry.queueIndex)
            }
        }
    }

    Text {
        objectName: "emptyFullscreenQueue"
        Layout.fillWidth: true
        Layout.fillHeight: true
        visible: !pane.liveDj && upNext.count === 0
        text: pane.autoplayEnabled ? qsTr("Nothing queued. Autoplay has this covered.") : qsTr("Nothing queued.")
        color: pane.mutedText
        font.pixelSize: 14
    }
}
