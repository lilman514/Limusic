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

Item {
    id: slot
    required property var modelData
    required property int index
    required property QueueList queueView
    default property alias content: body.data
    readonly property int queueIndex: index - queueView.leading
    readonly property int historyIndex: queueView.historyStart + index
    readonly property bool previous: index < queueView.played
    readonly property bool current: !previous && queueIndex < 0
    readonly property bool mixingIn: queueIndex === 0 && queueView.locked > 0
    readonly property bool movable: queueIndex >= queueView.locked && queueView.canMove
    readonly property bool lifted: queueView.reordering && queueView.dragFrom === queueIndex
    readonly property string sectionLabel: previous && index === 0 ? qsTr("PLAYED")
        : current ? qsTr("NOW PLAYING")
        : queueIndex === 0 && queueView.leading > 0 ? qsTr("UP NEXT") : ""
    readonly property bool overGrip: gripHover.hovered || (movable && queueView.hoveredGrip === queueIndex)
    readonly property bool gripHot: hover.hovered || overGrip || grip.activeFocus
    width: queueView.width - 8
    height: queueView.rowHeight + (sectionLabel ? 24 : 0)

    function focusGrip() { grip.forceActiveFocus(); }
    function playEntry() {
        if (previous) OrchardPlayback.playHistoryIndex(historyIndex);
        else if (!current && !mixingIn) OrchardPlayback.playQueueIndex(queueIndex);
    }

    Keys.onPressed: event => {
        if (!movable || !(event.modifiers & Qt.AltModifier)) return;
        if (event.key !== Qt.Key_Up && event.key !== Qt.Key_Down) return;
        event.accepted = true;
        queueView.moveSong(queueIndex, queueIndex + (event.key === Qt.Key_Up ? -1 : 1), true);
    }

    Text {
        visible: slot.sectionLabel !== ""
        x: 8
        y: 6
        text: slot.sectionLabel
        color: slot.queueView.mutedText
        font.pixelSize: 10
        font.bold: true
        font.letterSpacing: 1
    }

    Rectangle {
        visible: slot.queueView.reordering && slot.queueIndex === slot.queueView.dropIndex
        anchors.bottom: parent.bottom
        width: parent.width
        height: slot.queueView.rowHeight
        radius: 12
        color: Qt.alpha(slot.queueView.accentColor, 0.12)
        border.color: Qt.alpha(slot.queueView.accentColor, 0.38)
    }

    Item {
        id: moving
        width: parent.width
        height: slot.queueView.rowHeight
        anchors.bottom: parent.bottom
        opacity: slot.lifted ? 0 : slot.previous ? 0.65 : 1
        transform: Translate {
            y: {
                const list = slot.queueView;
                if (!list.reordering || slot.queueIndex < 0) return 0;
                if (slot.queueIndex > list.dragFrom && slot.queueIndex <= list.dropIndex) return -list.stride;
                if (slot.queueIndex < list.dragFrom && slot.queueIndex >= list.dropIndex) return list.stride;
                return 0;
            }
            Behavior on y {
                enabled: slot.queueView.reordering
                NumberAnimation { duration: 155; easing.type: Easing.OutCubic }
            }
        }

        HoverHandler { id: hover }
        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: point => slot.Window.window.showQueueMenu(moving, point.position, slot.modelData)
        }
        Rectangle {
            id: grip
            objectName: "queueDragHandle"
            visible: slot.movable || slot.mixingIn || slot.current
            opacity: !slot.movable || activeFocus || slot.queueView.showGrips ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
            anchors.verticalCenter: parent.verticalCenter
            x: 3
            width: 26
            height: 34
            radius: 9
            activeFocusOnTab: slot.movable
            color: slot.gripHot && slot.movable ? Qt.alpha(slot.queueView.accentColor, 0.13) : "transparent"
            border.color: activeFocus ? slot.queueView.accentColor : "transparent"
            Behavior on color { ColorAnimation { duration: 120 } }
            Accessible.role: Accessible.Grip
            Accessible.name: slot.mixingIn ? qsTr("Mixing in") : slot.current ? qsTr("Now playing")
                : qsTr("Drag to reorder %1").arg(slot.modelData.title || "")
            Accessible.description: slot.movable ? qsTr("Use Alt+Up or Alt+Down to move this song.") : ""
            ToolTip.visible: slot.overGrip && !slot.queueView.reordering
            ToolTip.delay: 600
            ToolTip.text: slot.mixingIn ? qsTr("Already mixing in") : slot.current ? qsTr("Now playing")
                : qsTr("Drag to reorder · Alt+↑ / Alt+↓")
            HoverHandler { id: gripHover }
            LucideIcon {
                anchors.centerIn: parent
                width: 17
                height: 17
                name: slot.movable ? "grip-vertical" : "audio-lines"
                color: slot.gripHot || !slot.movable ? slot.queueView.accentColor : slot.queueView.mutedText
            }
        }
        Item {
            id: body
            x: slot.queueView.gripWidth
            width: parent.width - x
            height: parent.height
        }
    }
}
