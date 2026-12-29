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

Item {
    id: bar

    required property real availableWidth
    property alias accentColor: timer.accentColor
    readonly property bool held: mode.hovered || timer.hovered || timer.menuOpen
    readonly property bool menuOpen: timer.menuOpen

    implicitWidth: Math.max(0, Math.min(availableWidth, row.implicitWidth))
    implicitHeight: 44
    enabled: opacity > 0.1

    Row {
        id: row
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        transformOrigin: Item.Right
        scale: Math.min(1, bar.width / Math.max(1, implicitWidth))

        PlaybackModeSwitch {
            id: mode
            objectName: "playbackModeSwitch"
        }

        SleepTimerButton {
            id: timer
            buttonSize: 44
            compact: bar.availableWidth < (mode.visible ? mode.implicitWidth + row.spacing : 0) + 170
        }
    }
}
