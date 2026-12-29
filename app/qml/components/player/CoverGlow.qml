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
import QtQuick.Effects

Item {
    id: root

    property url thumbnail: ""
    property color accentColor: "#f0eee7"
    property Item motionCover: null
    property real motionOpacity: 1
    property real strength: 1
    property real pulse: 0
    property bool playing: false
    property bool reactive: false

    Item {
        id: glowShape
        anchors.fill: parent
        visible: false
        layer.enabled: true

        Rectangle {
            anchors.fill: parent
            radius: 24
            color: root.accentColor
        }

        Image {
            anchors.fill: parent
            source: root.thumbnail
            sourceSize.width: 64
            sourceSize.height: 64
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            opacity: status === Image.Ready ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 400 } }
        }

        ShaderEffectSource {
            objectName: "coverLightFrame"
            anchors.fill: parent
            sourceItem: root.visible && root.motionOpacity > 0 && root.motionCover?.live ? root.motionCover : null
            visible: sourceItem !== null
            opacity: root.motionOpacity
            textureSize: Qt.size(128, 128)
            hideSource: false
            live: true
            smooth: true
        }
    }

    MultiEffect {
        id: glow
        property real breath: 0
        anchors.fill: glowShape
        source: glowShape
        autoPaddingEnabled: true
        blurEnabled: true
        blur: 1
        blurMax: 64
        saturation: 0.35
        scale: 1 + 0.06 * root.pulse
        opacity: root.strength * (!root.playing ? 0.14 : root.reactive ? 0.3 + 0.32 * root.pulse : 0.34 + 0.16 * breath)
        Behavior on opacity { enabled: !root.reactive; NumberAnimation { duration: 500 } }

        SequentialAnimation on breath {
            running: root.visible && root.playing && !root.reactive && !OrchardWindowState.idle
            loops: Animation.Infinite
            NumberAnimation { to: 1; duration: 2600; easing.type: Easing.InOutSine }
            NumberAnimation { to: 0; duration: 2600; easing.type: Easing.InOutSine }
        }
    }
}
