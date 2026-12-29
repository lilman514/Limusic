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
import QtQuick.Window

// One frame source for the backdrop, player controls and queue cover.
ImmersiveBackground {
    id: root

    property Item queueArtworkTarget: null
    property var cover: null
    property string detailThumbnail: ""
    property bool playerVisible: false
    property bool covered: false

    readonly property bool matchesTrack: !!cover?.frameSink && !!OrchardPlayback.track.id
        && ((!!OrchardPlayback.track.thumbnail && OrchardPlayback.track.thumbnail === detailThumbnail)
            || (!!OrchardPlayback.animatedArtworkUrl && cover.source.toString() === OrchardPlayback.animatedArtworkUrl))
    readonly property bool detailCover: !!cover?.frameSink && !queueArtworkTarget
        && (matchesTrack || (!OrchardPlayback.track.thumbnail && !OrchardPlayback.animatedArtworkUrl))
    readonly property color trackAccent: OrchardAppearance.animatedArtworkEnabled && !!OrchardPlayback.track.id
        && (!detailCover || matchesTrack) ? displayAccent : "transparent"
    readonly property bool followTrack: playerVisible || !!queueArtworkTarget

    source: OrchardAppearance.immersiveBackground ? (OrchardPlayback.track.thumbnail || detailThumbnail) : ""
    visible: OrchardAppearance.immersiveBackground
    watchAccent: followTrack && OrchardPlayback.playing && !OrchardWindowState.artworkIdle
    motionSink: detailCover ? cover.frameSink : OrchardPlayback.crossfadeActive && OrchardPlayback.crossfadeProgress >= 0.15
        ? null : trackLoop.item?.frameSink ?? null
    throttled: OrchardWindowState.backgroundIdle
    running: visible && !covered && (OrchardPlayback.playing || detailCover)
        && Window.window !== null && Window.window.visibility !== Window.Minimized && Window.window.visibility !== Window.Hidden
    speed: OrchardAppearance.speed
    intensity: OrchardAppearance.intensity
    saturation: OrchardAppearance.saturation
    brightness: OrchardAppearance.brightness

    Loader {
        id: trackLoop
        // The player colors can stay live with the background switched off.
        parent: root.queueArtworkTarget || root.parent
        anchors.fill: parent
        opacity: root.queueArtworkTarget ? 1 : 0
        active: OrchardAppearance.animatedArtworkEnabled && !!OrchardPlayback.animatedArtworkUrl
            && root.followTrack && !root.detailCover
        sourceComponent: AnimatedArtwork {
            objectName: "trackCover"
            source: OrchardPlayback.animatedArtworkUrl
            radius: root.queueArtworkTarget?.radius || 0
            cachedOnly: !root.queueArtworkTarget && !shouldPlay
            playing: OrchardPlayback.playing && root.followTrack
        }
    }
}
