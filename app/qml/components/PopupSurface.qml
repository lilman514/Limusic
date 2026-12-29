/* SPDX-License-Identifier: AGPL-3.0-or-later */

import QtQuick

Item {
    id: root

    property real radius: 17
    property color accent: OrchardAppearance.accent
    property color baseColor: OrchardAppearance.popupColor
    property Item backdrop: null
    property bool live: false
    readonly property real tintOpacity: backdrop ? Math.max(0.72, 1 - OrchardAppearance.popupTranslucency) : 1

    Rectangle {
        x: -4
        y: 2
        width: parent.width + 8
        height: parent.height + 6
        radius: root.radius + 4
        color: "#2e000000"
    }
    Rectangle {
        x: -2
        y: 1
        width: parent.width + 4
        height: parent.height + 4
        radius: root.radius + 2
        color: "#30000000"
    }

    Loader {
        anchors.fill: parent
        active: root.backdrop !== null && root.visible

        sourceComponent: Glass {
            backdrop: root.backdrop
            radius: root.radius
            live: root.live
            blurRadius: 32
            brightness: -0.20
            refraction: 0.23
            chromaticAberration: 0
            edgeHighlight: 0.16
            fresnel: 0.28
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: root.radius
        border.color: Qt.alpha(root.accent, 0.30)
        border.width: 1
        gradient: Gradient {
            GradientStop {
                position: 0
                color: Qt.alpha(Qt.tint(root.baseColor, Qt.alpha(root.accent, 0.14)), root.tintOpacity)
            }
            GradientStop {
                position: 1
                color: Qt.alpha(Qt.darker(root.baseColor, 1.25), root.tintOpacity)
            }
        }
    }
}
