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
import QtQuick.Layouts
import Orchard
import "../settings"

WelcomePage {
    title: qsTr("Make it look right")
    subtitle: qsTr("Pick how the player sits and how much the artwork shows off.")

    GridLayout {
        Layout.fillWidth: true
        columns: width < 450 ? 1 : 2
        columnSpacing: 12
        rowSpacing: 10

        WelcomeLayoutCard {
            canopy: false
            selected: OrchardAppearance.layoutStyle === "glade"
            onClicked: OrchardAppearance.layoutStyle = "glade"
        }

        WelcomeLayoutCard {
            canopy: true
            selected: OrchardAppearance.layoutStyle === "canopy"
            onClicked: OrchardAppearance.layoutStyle = "canopy"
        }
    }

    WelcomeRow {
        title: qsTr("Immersive background")
        hint: qsTr("Let the album art fill the whole window.")

        SettingsSwitch {
            checked: OrchardAppearance.immersiveBackground
            onToggled: OrchardAppearance.immersiveBackground = checked
            Accessible.name: qsTr("Immersive background")
        }
    }

    WelcomeRow {
        title: qsTr("Animated artwork")
        hint: qsTr("Moving covers for supported albums. Uses more bandwidth.")

        SettingsSwitch {
            checked: OrchardAppearance.animatedArtworkEnabled
            onToggled: OrchardAppearance.animatedArtworkEnabled = checked
            Accessible.name: qsTr("Animated artwork")
        }
    }

    WelcomeRow {
        title: qsTr("Show audio bitrate")
        hint: qsTr("Display the streaming bitrate in the player bar.")

        SettingsSwitch {
            checked: OrchardAppearance.showBitrate
            onToggled: OrchardAppearance.showBitrate = checked
            Accessible.name: qsTr("Show audio bitrate")
        }
    }
}
