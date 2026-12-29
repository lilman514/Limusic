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

CrossfadeModeForm {
    crossfadeEnabled: OrchardPlayback.crossfadeEnabled
    adaptiveAvailable: OrchardPlayback.adaptiveMix.available
    adaptiveMode: OrchardPlayback.adaptiveMix.mode
    djAvailable: Boolean(OrchardPlayback.djMixesAvailable)
    djActive: Boolean(OrchardPlayback.djMixes)
    inSession: Boolean(OrchardPlayback.djSessionActive)

    onPicked: value => {
        if (inSession || (value === "dj" && !djAvailable) || (value === "adaptive" && !adaptiveAvailable))
            return;
        // Auto Mix temporarily overrides the saved crossfade settings.
        OrchardPlayback.djMixes = value === "dj";
        if (value === "dj")
            return;
        if (value !== "off")
            OrchardPlayback.adaptiveMix.mode = value;
        OrchardPlayback.crossfadeEnabled = value !== "off";
    }
}
