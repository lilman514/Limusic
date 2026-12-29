/* SPDX-License-Identifier: AGPL-3.0-or-later */

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

Button {
    id: card

    required property bool canopy
    required property bool selected
    readonly property color accent: OrchardAppearance.accentStrong
    readonly property string description: canopy ? qsTr("Player docked at the top") : qsTr("Player floats at the bottom")

    text: canopy ? qsTr("Canopy") : qsTr("Glade")
    objectName: canopy ? "welcomeCanopy" : "welcomeGlade"
    Layout.fillWidth: true
    Layout.preferredWidth: 1
    hoverEnabled: true
    padding: 10
    Accessible.name: text
    Accessible.description: description
    Accessible.checkable: true
    Accessible.checked: selected

    background: Rectangle {
        radius: 15
        color: card.selected ? Qt.tint("#181d22", Qt.alpha(card.accent, 0.10))
            : card.hovered ? "#22262e" : "#181b20"
        border.color: card.visualFocus ? "#ffffff" : card.selected ? card.accent : "#343942"
    }

    contentItem: ColumnLayout {
        spacing: 9

        Rectangle {
            id: scene

            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(106, Math.min(132, width * 0.42))
            radius: 9
            clip: true
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "#34304c" }
                GradientStop { position: 0.55; color: "#22313d" }
                GradientStop { position: 1; color: "#2c493e" }
            }

            Rectangle {
                id: sidebar

                width: Math.round(scene.width * 0.23)
                height: scene.height
                color: "#ab10121c"

                Column {
                    x: 8
                    y: 12
                    width: parent.width - 16
                    spacing: 6

                    Repeater {
                        model: [0.76, 0.54, 0.66, 0.42]
                        Rectangle {
                            required property real modelData
                            width: Math.round(parent.width * modelData)
                            height: 3
                            radius: 1.5
                            color: index === 0 ? "#8bcab0" : "#47dbd7e9"
                            required property int index
                        }
                    }
                }
            }

            Rectangle {
                visible: !card.canopy
                x: sidebar.width + 9
                y: 10
                width: (scene.width - x) * 0.62
                height: 8
                radius: 4
                color: "#3bd7dce6"
            }

            ColumnLayout {
                x: sidebar.width + 9
                y: card.canopy ? 42 : 29
                width: scene.width - x - 9
                spacing: 6

                Rectangle {
                    Layout.preferredWidth: 43
                    Layout.preferredHeight: 4
                    radius: 2
                    color: "#98e3e8e5"
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Repeater {
                        model: [["#956b9e", "#52436f"], ["#a88563", "#5e455a"], ["#6e9f9b", "#345569"]]
                        Rectangle {
                            id: tile

                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.min(37, Math.max(22, width * 0.65))
                            radius: 4
                            gradient: Gradient {
                                GradientStop { position: 0; color: tile.modelData[0] }
                                GradientStop { position: 1; color: tile.modelData[1] }
                            }
                        }
                    }
                }
            }

            Rectangle {
                id: playerOutline

                x: sidebar.width + (card.canopy ? 7 : 12)
                y: card.canopy ? 8 : scene.height - height - 7
                width: scene.width - x - (card.canopy ? 7 : 12)
                height: 22
                radius: card.canopy ? 5 : 11
                color: "#e9242935"
                border.color: "#6cabc1c9"

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 5

                    Rectangle { width: 12; height: 12; radius: card.canopy ? 2 : 6; color: "#9d7fa2" }
                    Rectangle { width: 13; height: 2; anchors.verticalCenter: parent.verticalCenter; radius: 1; color: "#a3cad5da" }
                }

                LucideIcon {
                    anchors.centerIn: parent
                    width: 10
                    height: 10
                    name: "play"
                    color: "#ddf7eb"
                }

                Rectangle {
                    anchors.right: parent.right
                    anchors.rightMargin: 7
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.round(parent.width * 0.23)
                    height: 2
                    radius: 1
                    color: "#536777"

                    Rectangle { width: parent.width * 0.62; height: parent.height; radius: 1; color: "#8cdbb8" }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 4

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    Layout.fillWidth: true
                    text: card.text
                    color: "#f8f8f3"
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                }

                Text {
                    Layout.fillWidth: true
                    text: card.description
                    color: "#b8bec7"
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }
            }

            LucideIcon {
                Layout.preferredWidth: 16
                Layout.preferredHeight: 16
                visible: card.selected
                name: "check"
                color: card.accent
            }
        }
    }
}
