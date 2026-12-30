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
    property Item fullscreenArtworkTarget: null
    readonly property Item artworkTarget: fullscreenArtworkTarget || queueArtworkTarget
    property string trackSource: OrchardPlayback.animatedArtworkUrl || ""
    property var cover: null
    property string detailThumbnail: ""
    property bool playerVisible: false
    property bool covered: false

    readonly property bool matchesTrack: !!cover?.frameSink && !!OrchardPlayback.track.id
        && ((!!OrchardPlayback.track.thumbnail && OrchardPlayback.track.thumbnail === detailThumbnail)
            || (!!trackSource && cover.source.toString() === trackSource))
    readonly property bool detailCover: !trackSource && !!cover?.frameSink && !artworkTarget
        && (matchesTrack || !OrchardPlayback.track.thumbnail)
    readonly property bool trackMotion: OrchardAppearance.animatedArtworkEnabled && !!OrchardPlayback.track.id
        && (!detailCover || matchesTrack)
    readonly property color trackAccent: trackMotion ? displayAccent : "transparent"
    readonly property Item trackArtwork: !trackMotion || !followTrack ? null
        : detailCover ? (cover?.live ? cover : null) : (trackLoop.item?.live ? trackLoop.item : null)
    readonly property bool followTrack: playerVisible || !!artworkTarget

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
        // Move the running video with the cover. Its lifetime belongs to the song.
        parent: root.artworkTarget || root.parent
        width: root.artworkTarget?.width ?? 96
        height: root.artworkTarget?.height ?? 96
        opacity: root.artworkTarget ? 1 : 0
        active: OrchardAppearance.animatedArtworkEnabled && !!root.trackSource && root.followTrack
        sourceComponent: AnimatedArtwork {
            objectName: "trackCover"
            source: root.trackSource
            radius: root.artworkTarget?.radius || 0
            followsPlayer: true
            cachedOnly: !shouldPlay
            playing: OrchardPlayback.playing && root.followTrack
        }
    }
}
