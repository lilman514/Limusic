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

SettingsSegmented {
    id: root

    property bool crossfadeEnabled: true
    property bool adaptiveAvailable: false
    property bool djAvailable: false
    property bool djActive: false
    property bool inSession: false
    property string adaptiveMode: "standard"
    readonly property string hint: inSession ? qsTr("Your settings return after this session.")
        : currentValue === "dj" ? qsTr("Blend beats and stems in queue order.")
        : currentValue === "adaptive" ? qsTr("Let Limusic time each fade.")
        : currentValue === "standard" ? qsTr("Use the same fade length for every song.")
        : qsTr("Play songs without overlap.")

    enabled: !inSession
    currentValue: inSession || djActive ? "dj" : !crossfadeEnabled ? "off"
        : adaptiveAvailable && adaptiveMode === "adaptive" ? "adaptive" : "standard"
    model: [
        { value: "off", label: qsTr("Off") },
        { value: "standard", label: qsTr("Fixed"), name: qsTr("Fixed crossfade") },
        { value: "adaptive", label: qsTr("Smart fade"), name: qsTr("Smart fade"),
          enabled: root.adaptiveAvailable, tip: qsTr("Smart fades are unavailable with these playback settings.") },
        { value: "dj", label: qsTr("Auto Mix"), enabled: root.djAvailable || root.inSession,
          tip: qsTr("Auto Mix needs a supported track and local playback.") }
    ]
}
