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
import QtQuick
import QtQuick.Controls

Rectangle {
    id: root

    readonly property bool hovered: hover.hovered
    readonly property bool watching: OrchardMusicVideo.theater
    readonly property bool loading: watching && OrchardMusicVideo.status === "loading"
    readonly property real segment: Math.max(72, song.implicitWidth, video.implicitWidth)

    implicitWidth: 2 * segment + 8
    implicitHeight: 44
    radius: 22
    color: "#66000000"
    border.color: "#26ffffff"
    visible: OrchardMusicVideo.available
    enabled: visible && opacity > 0.1

    HoverHandler { id: hover }

    Rectangle {
        x: root.watching ? 4 + root.segment : 4
        y: 4
        width: root.segment
        height: 36
        radius: 18
        color: "#f0eee7"
        Behavior on x { NumberAnimation { duration: 220; easing.type: Easing.InOutCubic } }
    }

    component ModeButton: Button {
        id: choice
        required property bool selected
        Accessible.checked: selected
        implicitWidth: label.implicitWidth + 32
        width: root.segment
        height: 36
        background: Rectangle {
            radius: 18
            color: choice.hovered ? "#1affffff" : "transparent"
            border.color: choice.visualFocus ? "#8c9898" : "transparent"
        }
        contentItem: Label {
            id: label
            text: choice.text
            color: choice.selected ? "#0b0d0a" : "#f7f5f0"
            font.pixelSize: 13
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            Behavior on color { ColorAnimation { duration: 210 } }
        }
    }

    Row {
        x: 4
        y: 4
        ModeButton {
            id: song
            text: qsTr("Song")
            selected: !root.watching
            onClicked: if (OrchardMusicVideo.open) OrchardMusicVideo.hide()
        }
        ModeButton {
            id: video
            text: qsTr("Video")
            selected: root.watching
            onClicked: if (!root.watching) OrchardMusicVideo.show()
        }
    }

    Rectangle {
        visible: root.loading
        x: root.segment + 14
        y: 21
        width: 4
        height: 4
        radius: 2
        color: "#0b0d0a"
        SequentialAnimation on opacity {
            running: root.loading
            loops: Animation.Infinite
            NumberAnimation { to: 0.15; duration: 450 }
            NumberAnimation { to: 1; duration: 450 }
        }
    }
}
