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

ListView {
    id: view
    property var upcoming: OrchardPlayback.queue || []
    property var history: OrchardPlayback.history || []
    property bool continuous: OrchardPlayback.queueLayout === "continuous"
    property color accentColor: "#f0eee7"
    property color mutedText: "#a4a7a1"
    property int rowHeight: 62
    readonly property int stride: rowHeight + spacing
    readonly property string trackId: OrchardPlayback.track.id || ""
    property var currentTrack: ({})
    property int historyLimit: 8
    readonly property int historyStart: continuous ? 0 : Math.max(0, history.length - historyLimit)
    readonly property int played: history.length - historyStart
    readonly property int leading: played + (continuous && currentTrack.id ? 1 : 0)
    readonly property int locked: OrchardPlayback.crossfadeActive ? 1 : 0
    readonly property bool canMove: upcoming.length > locked + 1
    property int dragFrom: -1
    property int dropIndex: -1
    property real pointerY: 0
    property real pressY: 0
    property real grabOffset: 0
    property bool layingOut: false
    readonly property bool reordering: dragFrom >= 0
    // The drag rail receives hover over the dots and the gap beside the song.
    readonly property bool showGrips: queueHover.hovered || rail.containsMouse || reordering
    readonly property int hoveredGrip: rail.over
    readonly property int gripWidth: 32
    readonly property var picked: reordering ? upcoming[dragFrom] || {} : ({})

    clip: true
    cacheBuffer: 320
    boundsBehavior: Flickable.StopAtBounds
    interactive: !reordering
    readonly property var rows: history.slice(historyStart).concat(continuous && currentTrack.id ? [currentTrack] : [], upcoming)
    onRowsChanged: {
        const preserve = !layingOut && visible && count > 0;
        const anchor = preserve ? anchorRow() : null;
        const busy = layingOut;
        layingOut = true;
        model = rows;
        if (anchor && anchor.index < count) restoreRow(anchor, 0);
        layingOut = busy;
    }

    function openAtQueue() {
        if (!visible || !height) return;
        layingOut = true;
        historyLimit = Math.max(8, Math.ceil(height / stride) + 3);
        forceLayout();
        if (played < count)
            positionViewAtIndex(played, ListView.Beginning);
        else
            positionViewAtEnd();
        layingOut = false;
        if (contentHeight <= height && historyStart > 0) Qt.callLater(extendHistory);
    }

    // ListView estimates off-screen header heights. Anchor a visible row across model resets.
    function anchorRow() {
        const y = Math.max(originY, contentY);
        const index = indexAt(1, y + spacing + 1);
        const row = itemAtIndex(index);
        return row ? { index, bottom: row.y + row.height - contentY } : null;
    }

    function restoreRow(anchor, added) {
        forceLayout();
        if (!anchor) return;
        const index = anchor.index + added;
        positionViewAtIndex(index, ListView.Beginning);
        const row = itemAtIndex(index);
        if (row) contentY = Math.max(originY, Math.min(originY + contentHeight - height,
                                                    row.y + row.height - anchor.bottom));
    }

    function extendHistory() {
        if (!visible || !historyStart || reordering || contentY - originY > stride * 2) return;
        // Keep the same song at the same screen position as the scrollbar grows its range.
        layingOut = true;
        const anchor = anchorRow();
        const added = Math.min(historyStart, 10);
        historyLimit += added;
        restoreRow(anchor, added);
        layingOut = false;
    }

    onContentYChanged: {
        if (!layingOut && historyStart && contentY - originY < stride * 2)
            Qt.callLater(extendHistory);
    }
    onVisibleChanged: {
        if (visible) Qt.callLater(openAtQueue);
        else cancelDrag();
    }
    onHistoryChanged: Qt.callLater(openAtQueue)
    onContinuousChanged: Qt.callLater(openAtQueue)
    onTrackIdChanged: {
        currentTrack = OrchardPlayback.track;
        Qt.callLater(openAtQueue);
    }
    Component.onCompleted: {
        currentTrack = OrchardPlayback.track;
        Qt.callLater(openAtQueue);
    }
    onModelChanged: cancelDrag()
    onLockedChanged: if (reordering && (dragFrom < locked || dropIndex < locked)) cancelDrag()
    Keys.onEscapePressed: event => {
        event.accepted = reordering;
        if (reordering) cancelDrag();
    }

    function cancelDrag() {
        dragFrom = -1;
        dropIndex = -1;
    }

    function moveSong(from, to, keyboard) {
        if (from < locked || to < locked || from >= upcoming.length || to >= upcoming.length || from === to)
            return;
        const anchor = anchorRow();
        layingOut = true;
        OrchardPlayback.moveQueueItem(from, to);
        restoreRow(anchor, 0);
        if (keyboard) {
            positionViewAtIndex(leading + to, ListView.Contain);
            const target = itemAtIndex(leading + to);
            if (target) target.focusGrip();
        }
        layingOut = false;
    }

    function updateDrop(y) {
        pointerY = y;
        const steps = Math.round((contentY + y - pressY) / stride);
        dropIndex = Math.max(locked, Math.min(upcoming.length - 1, dragFrom + steps));
    }

    HoverHandler { id: queueHover; parent: view; blocking: false }

    // The view holds the mouse grab so the original delegate can scroll out of the cache.
    MouseArea {
        id: rail
        parent: view
        z: 4
        width: view.gripWidth
        height: view.height
        enabled: view.canMove
        hoverEnabled: true
        preventStealing: true
        function rowAt(y) {
            const hit = view.indexAt(1, y + view.contentY);
            const row = view.itemAtIndex(hit);
            return row && row.movable && y + view.contentY >= row.y + row.height - view.rowHeight ? row : null;
        }
        readonly property int over: {
            const row = containsMouse && !view.reordering ? rowAt(mouseY) : null;
            return row ? row.queueIndex : -1;
        }
        cursorShape: view.reordering ? Qt.ClosedHandCursor : over >= view.locked ? Qt.OpenHandCursor : Qt.ArrowCursor
        onPressed: mouse => {
            const row = rowAt(mouse.y);
            if (!row) {
                mouse.accepted = false;
                return;
            }
            const from = row.queueIndex;
            wheel.glide.stop();
            view.cancelFlick();
            view.forceActiveFocus();
            view.pressY = view.contentY + mouse.y;
            view.grabOffset = view.pressY - (row.y + row.height - view.rowHeight);
            view.dragFrom = from;
            view.updateDrop(mouse.y);
        }
        onPositionChanged: mouse => { if (view.reordering) view.updateDrop(mouse.y); }
        onCanceled: view.cancelDrag()
        onReleased: mouse => {
            if (!view.reordering) return;
            view.updateDrop(mouse.y);
            const from = view.dragFrom;
            const to = view.dropIndex;
            view.cancelDrag();
            view.moveSong(from, to, false);
        }
    }

    FrameAnimation {
        running: view.reordering && (view.pointerY < 42 || view.pointerY > view.height - 42)
        onTriggered: {
            const edge = view.pointerY < 42 ? view.pointerY - 42 : view.pointerY - view.height + 42;
            const delta = Math.max(-1, Math.min(1, edge / 42)) * 680 * Math.min(frameTime, 0.05);
            const first = view.pressY - view.grabOffset - (view.dragFrom - view.locked) * view.stride;
            const low = Math.max(view.originY, Math.min(view.contentY, first));
            const high = Math.max(low, view.originY + view.contentHeight - view.height);
            view.contentY = Math.max(low, Math.min(high, view.contentY + delta));
            view.updateDrop(view.pointerY);
        }
    }

    Rectangle {
        parent: view
        objectName: "queueDragPreview"
        visible: view.reordering
        z: 3
        x: 3
        y: Math.max(0, Math.min(view.height - height, view.pointerY - view.grabOffset))
        width: view.width - 13
        height: view.rowHeight
        radius: 13
        color: Qt.tint("#fc17181c", Qt.alpha(view.accentColor, 0.13))
        border.color: Qt.alpha(view.accentColor, 0.72)
        scale: visible ? 1 : 0.97
        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 6
            anchors.rightMargin: 14
            spacing: 10
            LucideIcon {
                Layout.preferredWidth: 17
                Layout.preferredHeight: 17
                name: "grip-vertical"
                color: view.accentColor
            }
            RoundedArtwork {
                Layout.preferredHeight: 40
                Layout.preferredWidth: 40
                radius: 8
                source: view.picked.thumbnail || ""
            }
            ColumnLayout {
                spacing: 2
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: view.picked.title || ""
                    color: "#faf9f6"
                    font.pixelSize: 13
                    font.bold: true
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    text: (view.picked.artists || []).join(", ") || view.picked.artist || ""
                    color: "#c7c6c3"
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }
            Text {
                text: view.dropIndex === view.locked ? qsTr("Up next") : qsTr("#%1").arg(view.dropIndex + 1 - view.locked)
                color: view.accentColor
                font.pixelSize: 12
                font.bold: true
            }
        }
    }

    ScrollBar.vertical: ScrollBar {
        id: bar
        policy: view.contentHeight > view.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
        active: view.visible
        contentItem: Rectangle {
            implicitWidth: 5
            radius: 3
            color: bar.pressed ? view.accentColor : bar.hovered ? "#88ffffff" : "#40ffffff"
        }
    }
    FlickableWheel { id: wheel; view: view; enabled: view.interactive }
}
