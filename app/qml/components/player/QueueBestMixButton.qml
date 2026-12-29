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

Loader {
    id: root
    objectName: "queueMixControl"
    required property var panel
    property int count: 0
    readonly property bool djOrder: Boolean(OrchardPlayback.djMixesAvailable)
    readonly property bool planned: OrchardPlayback.djPlaylist
    readonly property bool session: Boolean(OrchardPlayback.djSessionActive)
    readonly property var mix: OrchardPlayback.bestMix
    readonly property int done: mix.downloading ? mix.downloaded : mix.completed || 0
    readonly property string progress: mix.sorting ? qsTr("Finding transitions…")
        : mix.downloading ? qsTr("Downloading %1/%2").arg(done).arg(mix.total)
        : mix.busy ? qsTr("Analyzing %1/%2").arg(done).arg(mix.total) : ""
    active: !session && (planned || djOrder || (OrchardPlayback.crossfadeEnabled && OrchardPlayback.adaptiveMix.mode === "adaptive"))
    visible: active
    Layout.minimumWidth: 0
    sourceComponent: planned ? djBadge : mixAction

    Component {
        id: djBadge
        Rectangle {
            objectName: "djPlaylistBadge"
            implicitWidth: content.implicitWidth + 22
            implicitHeight: 28
            radius: height / 2
            color: Qt.alpha(root.panel.accentColor, 0.14)
            Accessible.role: Accessible.StaticText
            Accessible.name: label.text

            RowLayout {
                id: content
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 12
                spacing: 6

                LucideIcon {
                    Layout.preferredWidth: 13
                    Layout.preferredHeight: 13
                    name: "sparkles"
                    color: root.panel.accentColor
                }
                Text {
                    id: label
                    Layout.fillWidth: true
                    text: qsTr("Auto Mix")
                    color: root.panel.primaryText
                    elide: Text.ElideRight
                    font.pixelSize: 11
                    font.bold: true
                    Accessible.ignored: true
                }
            }
        }
    }

    Component {
        id: mixAction
        Button {
            id: bestMix
            function tint(color, alpha) {
                return Qt.rgba(color.r, color.g, color.b, alpha);
            }

            objectName: "bestMixButton"
            readonly property bool busy: root.mix.busy
            readonly property bool sorting: root.mix.sorting
            readonly property string compactText: sorting ? qsTr("Sorting…")
                : busy ? qsTr("%1 of %2").arg(root.done).arg(root.mix.total)
                : OrchardPlayback.bestMixSorted ? qsTr("Restore") : text
            TextMetrics {
                id: fullText
                text: bestMix.text
                font: orderText.font
                renderType: orderText.renderType
            }
            // Reserve the icon, gap and a little room for fractional font metrics.
            readonly property int iconSpace: 13 + 6
            implicitWidth: Math.ceil(Math.max(fullText.width, fullText.advanceWidth))
                           + leftPadding + rightPadding + iconSpace + 2
            readonly property real fraction: root.mix.total > 0 ? root.done / root.mix.total : 0
            text: busy ? root.progress
                  : OrchardPlayback.bestMixSorted ? qsTr("Restore order")
                  : qsTr("Reorder")
            enabled: !OrchardPlayback.crossfadeActive && (busy || OrchardPlayback.bestMixSorted || root.count > 1)
            implicitHeight: 28
            leftPadding: 10
            rightPadding: 12
            hoverEnabled: true
            Accessible.name: busy ? qsTr("Cancel reordering") : text
            Accessible.description: busy ? qsTr("%1 · Click to cancel").arg(root.progress)
                : OrchardPlayback.bestMixSorted ? qsTr("Return the remaining songs to their original order.")
                : root.djOrder ? qsTr("Reorder upcoming songs for better transitions and turn on Auto Mix.") : ""
            ToolTip.visible: hovered && Accessible.description.length > 0
            ToolTip.text: Accessible.description
            ToolTip.delay: 600
            onClicked: OrchardPlayback.toggleBestMix()

            background: Rectangle {
                radius: 8
                clip: true
                color: bestMix.tint(root.panel.accentColor, !bestMix.enabled ? 0.06 : bestMix.down ? 0.3 : bestMix.hovered ? 0.24 : 0.16)
                border.color: bestMix.activeFocus ? root.panel.accentColor : bestMix.tint(root.panel.accentColor, 0.28)
                Behavior on color { ColorAnimation { duration: 120 } }

                // Fills left to right while tracks are analyzed.
                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    radius: parent.radius
                    width: bestMix.busy ? parent.width * (bestMix.sorting ? 1 : bestMix.fraction) : 0
                    color: bestMix.tint(root.panel.accentColor, 0.22)
                    Behavior on width { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
                }
            }

            contentItem: RowLayout {
                spacing: 6
                opacity: bestMix.enabled ? 1 : 0.45

                LucideIcon {
                    id: mixIcon
                    Layout.preferredWidth: 13
                    Layout.preferredHeight: 13
                    visible: bestMix.availableWidth >= Math.ceil(orderText.implicitWidth) + bestMix.iconSpace
                    name: OrchardPlayback.bestMixSorted && !bestMix.busy ? "undo-2" : "sparkles"
                    color: root.panel.accentColor
                    NumberAnimation on rotation {
                        from: 0; to: 360; duration: 1400
                        loops: Animation.Infinite
                        running: bestMix.busy && root.panel.visible
                        onRunningChanged: if (!running) mixIcon.rotation = 0
                    }
                }

                Text {
                    id: orderText
                    objectName: "queueOrderText"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: bestMix.width < bestMix.implicitWidth ? bestMix.compactText : bestMix.text
                    horizontalAlignment: mixIcon.visible ? Text.AlignLeft : Text.AlignHCenter
                    elide: Text.ElideRight
                    color: root.panel.primaryText
                    font.pixelSize: 11
                    font.bold: true
                }
            }
        }
    }
}
