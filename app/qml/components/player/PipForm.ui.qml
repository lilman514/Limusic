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


import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtMultimedia

// Small music video player: the picture with a few controls over it.
Rectangle {
    id: root

    property bool chromeShown: true
    property bool playing: false
    readonly property bool busy: OrchardMusicVideo.status === "checking" || OrchardMusicVideo.status === "loading"
        || (picture.player !== null && (picture.player.mediaStatus === MediaPlayer.LoadingMedia
            || picture.player.mediaStatus === MediaPlayer.StalledMedia))

    property alias picture: picture
    property alias backButton: backButton
    property alias playButton: playButton
    property alias closeButton: closeButton

    width: 384
    height: 216
    color: "#000000"
    radius: 16
    layer.enabled: true
    layer.effect: MultiEffect {
        maskEnabled: true
        maskSource: cornerMask
    }

    Rectangle {
        id: cornerMask

        anchors.fill: parent
        radius: root.radius
        visible: false
        layer.enabled: true
    }

    TheaterPicture {
        id: picture

        anchors.fill: parent
    }

    BusyIndicator {
        anchors.centerIn: parent
        running: root.busy
    }

    Item {
        id: chrome

        anchors.fill: parent
        opacity: root.chromeShown ? 1 : 0
        visible: opacity > 0.01

        Behavior on opacity { NumberAnimation { duration: 200 } }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 64
            gradient: Gradient {
                GradientStop { position: 0; color: "#99000000" }
                GradientStop { position: 1; color: "#00000000" }
            }
        }

        TheaterButton {
            id: backButton

            anchors.left: parent.left
            anchors.top: parent.top
            anchors.margins: 8
            size: 36
            iconSize: 18
            glyph: "maximize"
            label: qsTr("Expand video")
        }

        TheaterButton {
            id: closeButton

            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 8
            size: 36
            iconSize: 18
            glyph: "x"
            label: qsTr("Close video")
        }

        TheaterButton {
            id: playButton

            anchors.centerIn: parent
            size: 52
            iconSize: 24
            fill: "#66000000"
            glyph: root.playing ? "pause" : "play"
            label: root.playing ? qsTr("Pause") : qsTr("Play")
        }
    }
}
