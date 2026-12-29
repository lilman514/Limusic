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
import QtQuick.Layouts

MenuItem {
    id: toggle

    required property color accentColor
    required property color primaryText
    required property color secondaryText
    readonly property string statusText: {
        if (!enabled)
            return OrchardLyrics.status === "loading" ? qsTr("Waiting for lyrics") : qsTr("No lyrics available");
        if (!OrchardTranslation.enabled)
            return "";
        if (OrchardTranslation.status === "downloading")
            return qsTr("Downloading %1 model · %2%").arg(OrchardTranslation.sourceName)
                    .arg(Math.round(OrchardTranslation.progress * 100));
        return OrchardTranslation.message || "";
    }

    objectName: "translateLyricsButton"
    text: qsTr("Translate lyrics")
    enabled: OrchardLyrics.status === "ready"
    checkable: true
    checked: OrchardTranslation.enabled
    implicitHeight: statusText.length ? 52 : 40
    horizontalPadding: 11
    indicator: null
    arrow: null
    Accessible.description: statusText
    ToolTip.visible: hovered && detail.truncated
    ToolTip.delay: 450
    ToolTip.text: statusText

    background: Rectangle {
        radius: 11
        color: toggle.highlighted ? "#18ffffff" : "transparent"
        Behavior on color { ColorAnimation { duration: 110 } }
    }

    contentItem: RowLayout {
        spacing: 8
        opacity: toggle.enabled ? 1 : 0.55
        LucideIcon {
            Layout.preferredWidth: 16
            Layout.preferredHeight: 16
            name: "languages"
            color: toggle.checked ? toggle.accentColor : toggle.secondaryText
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                Layout.fillWidth: true
                text: toggle.text
                color: toggle.primaryText
                font.pixelSize: 13
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
            Text {
                id: detail
                Layout.fillWidth: true
                visible: text.length > 0
                text: toggle.statusText
                color: toggle.secondaryText
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }
        Rectangle {
            implicitWidth: 30
            implicitHeight: 18
            radius: 9
            color: toggle.checked ? toggle.accentColor : "#40ffffff"
            Behavior on color { ColorAnimation { duration: 140 } }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                x: toggle.checked ? 15 : 3
                width: 12
                height: 12
                radius: 6
                color: toggle.checked ? "#171717" : toggle.primaryText
                Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
            }
        }
    }
}
