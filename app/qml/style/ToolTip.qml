/* SPDX-License-Identifier: AGPL-3.0-or-later */

import QtQuick
import QtQuick.Templates as T

T.ToolTip {
    id: tip

    implicitWidth: Math.min(292, label.implicitWidth + leftPadding + rightPadding)
    implicitHeight: label.implicitHeight + topPadding + bottomPadding
    x: parent ? (parent.width - width) / 2 : 0
    y: -height - 7
    margins: 8
    horizontalPadding: 12
    verticalPadding: 7
    font.pixelSize: 13
    font.weight: Font.Medium
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent | T.Popup.CloseOnReleaseOutsideParent

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 105; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; to: 0; duration: 80 }
    }

    contentItem: Text {
        id: label
        text: tip.text
        font: tip.font
        color: tip.palette.toolTipText
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
    }

    background: Item {
        Rectangle {
            x: -3
            y: 2
            width: parent.width + 6
            height: parent.height + 4
            radius: 14
            color: "#33000000"
        }

        Rectangle {
            anchors.fill: parent
            radius: 11
            border.color: Qt.alpha(tip.palette.highlight, 0.37)
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.tint(tip.palette.toolTipBase, Qt.alpha(tip.palette.highlight, 0.15)) }
                GradientStop { position: 1; color: Qt.darker(tip.palette.toolTipBase, 1.2) }
            }
        }
    }
}
