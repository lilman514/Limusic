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

// Playback settings. Layout lives in PlaybackSectionForm.ui.qml.
PlaybackSectionForm {
    id: root

    streamQuality: OrchardPlayback.streamQuality
    qobuzReachable: OrchardPlayback.qobuzReachable
    atmosAvailable: OrchardAppleMusic.atmosAvailable
    visualizerSwitch.checked: OrchardAppearance.showMixVisualizer
    visualizerSwitch.onToggled: OrchardAppearance.showMixVisualizer = visualizerSwitch.checked
    mixStyleChoice: OrchardPlayback.adaptiveMix.mixStyleChoice
    mixIntensity: OrchardPlayback.adaptiveMix.intensity
    crossfadeDuration: OrchardPlayback.crossfadeDuration
    gaplessEnabled: OrchardPlayback.gaplessEnabled
    exponentialVolumeEnabled: OrchardPlayback.exponentialVolumeEnabled
    autoplayEnabled: OrchardPlayback.autoplayEnabled
    slopAction: OrchardPlayback.slop.action
    slopAudioScan: OrchardPlayback.slop.audioScan
    nonMusicSkipMode: OrchardPlayback.nonMusicSkipMode
    queueLayout: OrchardPlayback.queueLayout

    streamQualityPicker.onPicked: value => OrchardPlayback.streamQuality = value
    slopPicker.onPicked: value => OrchardPlayback.slop.action = value
    nonMusicPicker.onPicked: value => OrchardPlayback.nonMusicSkipMode = value
    queueLayoutPicker.onPicked: value => OrchardPlayback.queueLayout = value

    mixStylePicker.onPicked: value => OrchardPlayback.adaptiveMix.mixStyleChoice = value

    // Replan once per drag. Keyboard and wheel adjustments can move without a press.
    Connections {
        target: root.intensityControl.slider
        function onMoved() { root.commitIntensity() }
        function onPressedChanged() { root.commitIntensity() }
    }

    function commitIntensity() {
        const slider = root.intensityControl.slider;
        if (!slider.pressed && Math.round(slider.value) !== root.mixIntensity)
            OrchardPlayback.adaptiveMix.intensity = Math.round(slider.value);
    }

    crossfadeLength.onMoved: function(value) {
        OrchardPlayback.crossfadeDuration = Math.round(value);
    }
    gaplessSwitch.onToggled: OrchardPlayback.gaplessEnabled = gaplessSwitch.checked
    exponentialVolumeSwitch.onToggled: OrchardPlayback.exponentialVolumeEnabled = exponentialVolumeSwitch.checked
    autoplaySwitch.onToggled: OrchardPlayback.autoplayEnabled = autoplaySwitch.checked
    slopAudioSwitch.onToggled: OrchardPlayback.slop.audioScan = slopAudioSwitch.checked
}
