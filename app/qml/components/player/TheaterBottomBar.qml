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
import QtQuick.Window

// Video controls overlay the bottom of the picture.
Item {
    id: root

    property color accentColor: "#f0eee7"
    readonly property bool menuOpen: qualityMenu.visible || volume.pressed || scrubber.pressed
    readonly property bool compact: width < 1190
    readonly property bool narrow: width < 1040
    readonly property real level: OrchardConnect.controlling ? OrchardConnect.remoteVolume : OrchardHome.volume
    property real lastAudible: 0.25
    readonly property string elapsed: timeLabel(scrubber.pressed ? scrubber.value : OrchardPlayback.position)
                                      + "  /  " + timeLabel(OrchardPlayback.duration)

    function setLevel(value) {
        const next = Math.max(0, Math.min(1, value));
        if (level > 0 && next === 0)
            lastAudible = level;
        if (OrchardConnect.controlling)
            OrchardConnect.setRemoteVolume(next);
        else
            OrchardHome.volume = next;
    }

    readonly property var track: OrchardPlayback.track || ({})
    readonly property bool windowFullScreen: Window.window !== null && Window.window.visibility === Window.FullScreen

    function heightLabel(height) {
        return height >= 2160 ? qsTr("4K") : height + "p";
    }

    function timeLabel(seconds) {
        if (!Number.isFinite(seconds) || seconds < 0)
            return "0:00";
        const total = Math.floor(seconds);
        return Math.floor(total / 60) + ":" + String(total % 60).padStart(2, "0");
    }

    Slider {
        id: scrubber

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: 40
        anchors.rightMargin: 40
        anchors.topMargin: -9
        height: 18
        from: 0
        to: Math.max(1, OrchardPlayback.duration)
        enabled: OrchardPlayback.duration > 0
        hoverEnabled: true
        Accessible.name: qsTr("Seek")
        // Holds the drag position until release; seeking per pixel would thrash the stream.
        onPressedChanged: if (!pressed) OrchardPlayback.seek(value)

        Binding on value {
            value: OrchardPlayback.position
            when: !scrubber.pressed
        }

        background: Rectangle {
            x: scrubber.leftPadding
            y: scrubber.topPadding + scrubber.availableHeight / 2 - height / 2
            width: scrubber.availableWidth
            height: scrubber.hovered || scrubber.pressed ? 5 : 3
            radius: height / 2
            color: "#2effffff"

            Rectangle {
                width: scrubber.visualPosition * parent.width
                height: parent.height
                radius: parent.radius
                color: root.accentColor
            }

            // SponsorBlock spans, drawn over the progress so they read in both halves.
            Repeater {
                model: OrchardPlayback.skipSegments || []

                Rectangle {
                    required property var modelData

                    x: parent.width * modelData.startTime / scrubber.to
                    width: Math.max(2, parent.width * (modelData.endTime - modelData.startTime) / scrubber.to)
                    height: parent.height
                    color: modelData.category === "music_offtopic" ? "#ff9f43" : "#00d1a0"
                    opacity: 0.85
                }
            }

            Behavior on height { NumberAnimation { duration: 90 } }
        }

        handle: Rectangle {
            x: scrubber.leftPadding + scrubber.visualPosition * (scrubber.availableWidth - width)
            y: scrubber.topPadding + scrubber.availableHeight / 2 - height / 2
            width: 12
            height: 12
            radius: 6
            color: root.accentColor
            scale: scrubber.pressed ? 1.2 : scrubber.hovered ? 1 : 0.85

            Behavior on scale { NumberAnimation { duration: 90 } }
        }
    }

    Label {
        visible: root.compact
        anchors.right: scrubber.right
        anchors.bottom: scrubber.top
        anchors.bottomMargin: 4
        text: root.elapsed
        color: root.accentColor
        font.pixelSize: 13
        font.features: { "tnum": 1 }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: root.narrow ? 24 : 40
        anchors.rightMargin: root.narrow ? 24 : 40
        anchors.topMargin: 14
        spacing: root.compact ? 12 : 24

        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignVCenter
            spacing: 6

            Label {
                Layout.fillWidth: true
                text: root.track.title || ""
                color: "#f7f5f0"
                font.pixelSize: root.compact ? 24 : 32
                font.weight: Font.Bold
                font.letterSpacing: -0.6
                elide: Text.ElideRight
            }

            Label {
                Layout.fillWidth: true
                text: (root.track.artists || []).join(", ") || root.track.artist || ""
                color: "#c3c6bf"
                font.pixelSize: 15
                elide: Text.ElideRight
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignVCenter
            spacing: root.narrow ? 12 : 20

            TheaterButton {
                glyph: "skip-back"
                label: qsTr("Previous")
                size: 48
                iconSize: 22
                enabled: OrchardPlayback.canGoPrevious
                onClicked: OrchardPlayback.previous()
            }

            TheaterButton {
                glyph: OrchardPlayback.playing ? "pause" : "play"
                label: OrchardPlayback.playing ? qsTr("Pause") : qsTr("Play")
                size: 64
                iconSize: 24
                fill: root.accentColor
                iconColor: "#0b0d0a"
                onClicked: OrchardPlayback.toggle()
            }

            TheaterButton {
                glyph: "skip-forward"
                label: qsTr("Next")
                size: 48
                iconSize: 22
                enabled: OrchardPlayback.canGoNext
                onClicked: OrchardPlayback.next()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignVCenter
            spacing: root.narrow ? 1 : 6

            Item { Layout.fillWidth: true }

            Label {
                visible: !root.compact
                Layout.rightMargin: 6
                text: root.elapsed
                color: "#c3c6bf"
                font.pixelSize: 13
                font.features: { "tnum": 1 }
            }

            Row {
                Layout.alignment: Qt.AlignVCenter
                Layout.rightMargin: root.narrow ? 4 : 8
                height: root.narrow ? 36 : 44

                TheaterButton {
                    objectName: "theaterMute"
                    glyph: root.level > 0 ? "volume-2" : "volume-x"
                    label: root.level > 0 ? qsTr("Mute") : qsTr("Unmute")
                    size: root.narrow ? 36 : 44
                    onClicked: root.setLevel(root.level > 0 ? 0 : root.lastAudible)
                }

                Slider {
                    id: volume

                    objectName: "theaterVolume"
                    width: root.narrow ? 72 : root.compact ? 88 : 104
                    height: parent.height
                    padding: 3
                    from: 0
                    to: 1
                    stepSize: 0.01
                    hoverEnabled: true
                    Accessible.name: qsTr("Volume")
                    value: root.level
                    onMoved: root.setLevel(value)
                    ToolTip.visible: hovered || pressed
                    ToolTip.text: Math.round(value * 100) + "%"

                    background: Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        x: volume.leftPadding
                        width: volume.availableWidth
                        height: 4
                        radius: 2
                        color: "#55ffffff"

                        Rectangle {
                            width: volume.visualPosition * parent.width
                            height: parent.height
                            radius: parent.radius
                            color: root.accentColor
                        }
                    }

                    handle: Rectangle {
                        x: volume.leftPadding + volume.visualPosition * (volume.availableWidth - width)
                        anchors.verticalCenter: parent.verticalCenter
                        width: 12
                        height: 12
                        radius: 6
                        color: root.accentColor
                        scale: volume.pressed || volume.hovered || volume.activeFocus ? 1.15 : 0.85
                    }
                }

                WheelHandler {
                    target: null
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: function(event) {
                        const delta = event.angleDelta.y || -event.angleDelta.x;
                        root.setLevel(root.level + (event.inverted ? -delta : delta) / 120 * 0.05);
                    }
                }
            }

            LikeButton {
                implicitWidth: 44
                implicitHeight: 44
                iconSize: 20
                iconColor: "#f7f5f0"
            }

            Button {
                id: qualityButton

                implicitHeight: 36
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Accessible.name: qsTr("Video quality")
                ToolTip.visible: hovered && !qualityMenu.visible
                ToolTip.delay: 500
                ToolTip.text: qsTr("Video quality")
                onClicked: qualityMenu.visible ? qualityMenu.close() : qualityMenu.open()

                background: Rectangle {
                    radius: 18
                    color: qualityButton.hovered || qualityMenu.visible ? "#1fffffff" : "#0fffffff"
                    border.color: qualityButton.activeFocus ? root.accentColor : "#14ffffff"
                }

                contentItem: Label {
                    text: OrchardMusicVideo.height > 0 ? root.heightLabel(OrchardMusicVideo.height) : qsTr("Quality")
                    color: "#f7f5f0"
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    font.features: { "tnum": 1 }
                    leftPadding: 12
                    rightPadding: 12
                    verticalAlignment: Text.AlignVCenter
                }

                TheaterQualityMenu {
                    id: qualityMenu

                    y: -implicitHeight - 8
                    x: qualityButton.width - width
                    accentColor: root.accentColor
                }
            }

            TheaterButton {
                glyph: "picture-in-picture-2"
                label: qsTr("Picture in picture")
                onClicked: {
                    if (root.windowFullScreen)
                        Window.window.showNormal();
                    OrchardMusicVideo.mini = true;
                }
            }

            TheaterButton {
                glyph: root.windowFullScreen ? "minimize" : "maximize"
                label: root.windowFullScreen ? qsTr("Exit full screen") : qsTr("Full screen")
                onClicked: root.windowFullScreen ? Window.window.showNormal() : Window.window.showFullScreen()
            }
        }
    }
}
