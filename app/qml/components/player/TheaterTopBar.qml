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


import Orchard
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Upper theater bar: minimize, artist, Song/Video switch and the Up next toggle.
RowLayout {
    id: root

    property color accentColor: "#f0eee7"
    property bool upNextOpen: false
    readonly property bool menuOpen: modes.menuOpen
    signal upNextToggled()

    spacing: 12

    TheaterButton {
        glyph: "chevron-down"
        label: qsTr("Minimize video")
        outlined: true
        onClicked: OrchardMusicVideo.mini = true
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: root.width >= 560
        Layout.minimumWidth: 0
        Layout.leftMargin: 4
        spacing: 4

        Label {
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: qsTr("MUSIC VIDEO")
            color: "#8d928a"
            font.pixelSize: 11
            font.weight: Font.DemiBold
            font.letterSpacing: 1.8
        }

        Label {
            Layout.fillWidth: true
            text: ((OrchardPlayback.track || {}).artists || []).join(", ") || (OrchardPlayback.track || {}).artist || ""
            color: "#c3c6bf"
            font.pixelSize: 14
            font.weight: Font.Medium
            elide: Text.ElideRight
        }
    }

    PlaybackModeBar {
        id: modes
        accentColor: root.accentColor
        availableWidth: Math.max(0, root.width - 144)
    }

    TheaterButton {
        glyph: "list-video"
        label: qsTr("Up next")
        active: root.upNextOpen
        onClicked: root.upNextToggled()
    }
}
