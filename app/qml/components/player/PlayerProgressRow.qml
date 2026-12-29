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
import Orchard
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Elapsed time, seek slider and total time. Canopy puts the times under the slider.
Item {
    id: row

    // The player bar this lives in; it owns the colours and helpers.
    required property Item bar
    readonly property bool stacked: bar.canopy

    Layout.fillWidth: true
    Layout.minimumWidth: 160
    Layout.alignment: Qt.AlignVCenter
    implicitHeight: stacked ? 34 : 24

    property real mixAmount: OrchardPlayback.crossfadeActive ? 1 : 0
    Behavior on mixAmount { NumberAnimation { duration: 700; easing.type: Easing.OutCubic } }

    // Measure time labels independently of the width assigned by the layout.
    TextMetrics { id: elapsedMetrics; font: elapsed.font; text: elapsed.text }
    TextMetrics { id: totalMetrics; font: total.font; text: total.text }

    Text {
        id: elapsed

        visible: stacked || !bar.compact
        x: 0
        y: stacked ? parent.height - height : (parent.height - height) / 2
        text: bar.timeLabel(progress.pressed ? progress.value : OrchardPlayback.displayPosition)
        color: bar.secondaryText
        font.pixelSize: stacked ? 9 : 10
        horizontalAlignment: stacked ? Text.AlignLeft : Text.AlignRight
        width: stacked ? elapsedMetrics.width : 30
    }

    Slider {
        id: progress
        objectName: "barProgress"

        x: row.stacked || row.bar.compact ? 0 : elapsed.width + 8
        y: row.stacked ? 0 : (row.height - height) / 2
        width: row.stacked || row.bar.compact ? row.width : row.width - x - total.width - 8
        height: row.stacked ? 18 : implicitHeight
        from: 0
        to: Math.max(1, OrchardPlayback.displayDuration)
        value: pressed ? value : OrchardPlayback.displayPosition
        enabled: OrchardPlayback.duration > 0 && !OrchardPlayback.loading && !OrchardPlayback.errorMessage && !OrchardPlayback.crossfadeActive
        live: true
        hoverEnabled: true
        onPressedChanged: {
            if (!pressed && enabled)
                OrchardPlayback.seek(value);

        }

        background: Item {
            x: progress.leftPadding
            y: progress.topPadding
            width: progress.availableWidth
            height: progress.availableHeight

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                height: OrchardPlayback.crossfadeActive ? 6 : progress.hovered || progress.pressed ? 5 : 3
                radius: height / 2
                color: bar.trackColor

                Behavior on height {
                    NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                }

                MixDotFill {
                    objectName: "barProgressFill"
                    anchors.fill: parent
                    fraction: progress.visualPosition
                    baseColor: bar.accentColor
                    dotColor: bar.mixAccentColor
                    amount: row.mixAmount
                    maxBand: 160
                    rows: 2
                }
            }
        }

        handle: Rectangle {
            x: progress.leftPadding + progress.visualPosition * (progress.availableWidth - width)
            y: progress.topPadding + progress.availableHeight / 2 - height / 2
            width: OrchardPlayback.crossfadeActive ? 14 : 11
            height: width
            radius: width / 2
            scale: OrchardPlayback.crossfadeActive ? 1 : progress.pressed ? 1.15 : progress.hovered ? 1 : 0
            opacity: scale > 0 ? 1 : 0
            color: OrchardPlayback.crossfadeActive ? "#ffffff" : bar.accentColor

            Behavior on width {
                NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
            }

            Behavior on scale {
                NumberAnimation { duration: 100; easing.type: Easing.OutCubic }
            }

            Behavior on opacity {
                NumberAnimation { duration: 100 }
            }
        }

        Behavior on value {
            enabled: OrchardPlayback.crossfadeActive
            NumberAnimation {
                duration: 70
                easing.type: Easing.Linear
            }
        }
    }

    Text {
        id: djMethod
        objectName: "playerDjMethod"
        readonly property var mix: OrchardPlayback.adaptiveMix
        readonly property string label: OrchardPlayback.renderedMix ? mix.mixStyle
            : OrchardPlayback.crossfadeActive ? qsTr("Short fade") : ""
        readonly property string details: OrchardPlayback.renderedMix && mix.measuredOverlap >= 0
            ? qsTr("%1 · %2 s together").arg(label).arg(mix.measuredOverlap.toFixed(1)) : label
        visible: (OrchardPlayback.djMixes || OrchardPlayback.djSessionActive) && label.length > 0
        width: row.stacked ? Math.max(0, row.width - 2 * Math.max(elapsed.width, total.width) - 10) : progress.width
        anchors.horizontalCenter: progress.horizontalCenter
        y: row.stacked ? row.height - height : row.height / 2 + 10
        horizontalAlignment: Text.AlignHCenter
        text: width >= fullLabel.width ? details : label
        font.pixelSize: 10
        font.weight: Font.DemiBold
        font.features: { "tnum": 1 }
        color: OrchardPlayback.crossfadeActive ? bar.mixAccentColor : bar.accentColor
        elide: Text.ElideRight
        Accessible.name: details
        ToolTip.text: details
        ToolTip.visible: methodHover.hovered && (truncated || text !== details)
        HoverHandler { id: methodHover }
        TextMetrics { id: fullLabel; text: djMethod.details; font: djMethod.font }
    }

    Text {
        id: total

        visible: stacked || !bar.compact
        x: parent.width - width
        y: stacked ? parent.height - height : (parent.height - height) / 2
        text: OrchardPlayback.displayDuration > 0 ? bar.timeLabel(OrchardPlayback.displayDuration) : "-:--"
        color: bar.secondaryText
        font.pixelSize: stacked ? 9 : 10
        horizontalAlignment: stacked ? Text.AlignRight : Text.AlignLeft
        width: stacked ? totalMetrics.width : 30
    }
}
