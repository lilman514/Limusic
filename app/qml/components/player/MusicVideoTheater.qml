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
import QtQuick.Window
import QtMultimedia

// Full-window music video. Controls float over the picture and fade out while it plays.
Rectangle {
    id: root

    readonly property color accentColor: "#f0eee7"
    readonly property real barHeight: 120
    property bool upNextOpen: false
    property bool chromeShown: true
    // Shared decoder from Main.qml; the picture takes it while live.
    property MediaPlayer player: null
    property bool pictureLive: true
    // Controls stay up while something on them is in use or the picture is not playing.
    readonly property bool chromeHeld: upNextOpen || topBar.menuOpen || bottomBar.menuOpen || topHover.hovered || bottomHover.hovered
                                      || !OrchardPlayback.playing || OrchardMusicVideo.status !== "ready"

    readonly property bool hasPicture: picture.nativePicture || picture.known
    color: "transparent"
    focus: true

    function wake() {
        root.chromeShown = true;
        idleTimer.restart();
    }

    function toggleFullScreen() {
        const win = root.Window.window;
        if (win)
            win.visibility === Window.FullScreen ? win.showNormal() : win.showFullScreen();
    }

    onChromeHeldChanged: if (!chromeHeld) idleTimer.restart()

    Timer {
        id: idleTimer

        interval: 2500
        onTriggered: if (!root.chromeHeld) root.chromeShown = false
    }

    // Passive, so it sees pointer motion even over the controls.
    HoverHandler {
        property point last: Qt.point(-1, -1)

        cursorShape: root.chromeShown ? Qt.ArrowCursor : Qt.BlankCursor
        onPointChanged: {
            const pos = point.scenePosition;
            // Animated items resend hover under a still cursor; only real movement counts.
            if (Math.abs(pos.x - last.x) < 1 && Math.abs(pos.y - last.y) < 1)
                return;
            last = pos;
            root.wake();
        }
    }

    Shortcut {
        sequence: "Esc"
        enabled: OrchardMusicVideo.theater
        onActivated: {
            if (root.Window.window && root.Window.window.visibility === Window.FullScreen)
                root.Window.window.showNormal();
            else if (root.hasPicture)
                OrchardMusicVideo.mini = true;
            else
                OrchardMusicVideo.hide();
        }
    }

    // Swallows clicks, hovers and wheel scrolls so the background stays inert.
    MouseArea {
        id: blocker

        anchors.fill: parent
        // hoverEnabled keeps hover from reaching items underneath.
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        onWheel: function(wheel) { wheel.accepted = true; }
    }

    // Takes an immediate exclusive grab so the blocker MouseArea cannot steal taps.
    TapHandler {
        gesturePolicy: TapHandler.WithinBounds
        onTapped: root.wake()
    }

    TheaterPicture {
        id: picture

        anchors.fill: parent
        player: root.player
        live: root.pictureLive

        // Single tap waits out the double-tap window so a double click never blips the audio.
        TapHandler {
            gesturePolicy: TapHandler.WithinBounds
            onSingleTapped: {
                OrchardPlayback.toggle();
                root.wake();
            }
            onDoubleTapped: root.toggleFullScreen()
        }
    }

    // Some broken streams load without producing a frame or reporting a decoder error.
    Timer {
        interval: 12000
        running: root.pictureLive && !root.hasPicture && OrchardPlayback.playing
                 && OrchardMusicVideo.status === "ready" && !OrchardMusicVideo.nativePicture
        onTriggered: OrchardMusicVideo.decoderFailed()
    }

    BusyIndicator {
        anchors.centerIn: parent
        running: OrchardMusicVideo.status === "checking" || OrchardMusicVideo.status === "loading"
                 || (root.player !== null && (root.player.mediaStatus === MediaPlayer.StalledMedia
                     || (OrchardMusicVideo.status === "ready" && root.player.mediaStatus === MediaPlayer.LoadingMedia)))
    }

    // Shown even while the controls are hidden, like a player's own skip offer.
    TheaterSkipButton {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: root.upNextOpen ? 408 : 40
        anchors.bottomMargin: root.chromeShown ? root.barHeight + 24 : 40

        Behavior on anchors.bottomMargin { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
    }

    Loader {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: root.barHeight
        anchors.bottomMargin: root.barHeight
        width: 380
        active: root.upNextOpen
        sourceComponent: TheaterUpNext {
            onCloseRequested: root.upNextOpen = false
        }
    }

    // Upper controls on a scrim that keeps them legible over bright footage.
    Item {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: root.barHeight + 40
        opacity: root.chromeShown ? 1 : 0
        visible: opacity > 0.01

        Behavior on opacity { NumberAnimation { duration: 250 } }

        HoverHandler { id: topHover }

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: "#b3000000" }
                GradientStop { position: 1; color: "#00000000" }
            }
        }

        TheaterTopBar {
            id: topBar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 40
            anchors.rightMargin: 40
            height: root.barHeight
            accentColor: root.accentColor
            upNextOpen: root.upNextOpen
            onUpNextToggled: root.upNextOpen = !root.upNextOpen
        }
    }

    Item {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: root.barHeight + 60
        opacity: root.chromeShown ? 1 : 0
        visible: opacity > 0.01

        Behavior on opacity { NumberAnimation { duration: 250 } }

        HoverHandler { id: bottomHover }

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: "#00000000" }
                GradientStop { position: 1; color: "#cc000000" }
            }
        }

        TheaterBottomBar {
            id: bottomBar

            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: root.barHeight
            accentColor: root.accentColor
        }
    }
}
