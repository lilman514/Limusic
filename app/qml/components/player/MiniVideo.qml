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
import QtMultimedia

// Music video in a corner of the main window after the theater is minimized.
// Drag it anywhere; on release it settles in the nearest corner.
PipForm {
    id: root

    required property Item area
    property MediaPlayer player: null
    property bool live: true
    // Room kept free for the top bar and the player bar.
    property real topInset: 72
    property real bottomInset: 110
    readonly property real margin: 20
    readonly property int corner: OrchardMusicVideo.miniCorner
    property real offsetX: 0
    property real offsetY: 0

    function cornerX(c) {
        return c % 2 === 1 ? area.width - width - margin : margin;
    }

    function cornerY(c) {
        return c >= 2 ? area.height - height - bottomInset : topInset;
    }

    function settle() {
        const startX = x;
        const startY = y;
        const right = startX + width / 2 > area.width / 2;
        const bottom = startY + height / 2 > area.height / 2;
        const dest = (bottom ? 2 : 0) + (right ? 1 : 0);
        OrchardMusicVideo.miniCorner = dest;
        offsetX = startX - cornerX(dest);
        offsetY = startY - cornerY(dest);
        glide.duration = Math.min(530, 310 + Math.hypot(offsetX, offsetY) * 0.42);
        glide.restart();
    }

    function wake() {
        chromeShown = true;
        idleTimer.restart();
    }

    width: Math.round(Math.min(360, Math.max(240, area.width * 0.26)))
    height: Math.round(width * 9 / 16)
    x: Math.max(0, Math.min(area.width - width, cornerX(corner) + offsetX))
    y: Math.max(0, Math.min(area.height - height, cornerY(corner) + offsetY))
    chromeShown: false
    picture.player: player
    picture.live: live
    playing: OrchardPlayback.playing
    backButton.onClicked: OrchardMusicVideo.mini = false
    closeButton.onClicked: OrchardMusicVideo.hide()
    playButton.onClicked: OrchardPlayback.toggle()

    NumberAnimation {
        id: glide

        target: root
        properties: "offsetX,offsetY"
        to: 0
        easing.type: Easing.OutBack
        easing.overshoot: 0.65
    }

    Timer {
        id: idleTimer

        interval: 2000
        onTriggered: if (!root.backButton.hovered && !root.closeButton.hovered && !root.playButton.hovered && OrchardPlayback.playing) root.chromeShown = false
    }

    HoverHandler {
        property point last: Qt.point(-1, -1)

        onPointChanged: {
            const pos = point.position;
            if (Math.abs(pos.x - last.x) < 1 && Math.abs(pos.y - last.y) < 1)
                return;
            last = pos;
            root.wake();
        }
        onHoveredChanged: if (!hovered && OrchardPlayback.playing) root.chromeShown = false
    }

    DragHandler {
        id: drag

        property point origin
        target: null
        onActiveChanged: {
            if (active) {
                glide.stop();
                origin = Qt.point(root.offsetX, root.offsetY);
            } else {
                root.settle();
            }
        }
        onTranslationChanged: {
            if (!active)
                return;
            root.offsetX = origin.x + activeTranslation.x;
            root.offsetY = origin.y + activeTranslation.y;
        }
    }

    TapHandler {
        onDoubleTapped: OrchardMusicVideo.mini = false
    }
}
