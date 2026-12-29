/*
 * Copyright (C) 2026 SFG545
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

pragma ComponentBehavior: Bound

import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FullscreenIconButton {
    id: root

    property bool below: false
    property bool available: true
    readonly property bool canChooseSource: !song.startsWith("local:") && providers.length > 0
    readonly property string song: OrchardLyrics.trackId || ""
    readonly property var providers: OrchardLyrics.providerSettings.providers.filter(provider => provider.enabled)
    readonly property string sourceName: OrchardLyrics.source ? OrchardLyrics.providerSettings.label(OrchardLyrics.source) : ""
    readonly property bool menuOpen: menu.visible
    signal chosen()

    objectName: "lyricsSourceButton"
    glyph: "book-open"
    active: menu.visible
    visible: available && song.length > 0 && (canChooseSource || OrchardLyrics.status === "ready")
    Accessible.name: qsTr("Lyrics settings")
    ToolTip.visible: hovered && !menu.visible
    ToolTip.text: sourceName ? qsTr("Lyrics settings · %1").arg(sourceName) : Accessible.name
    onClicked: menu.visible ? menu.close() : menu.open()
    onVisibleChanged: if (!visible && menu.visible) menu.close()
    onEnabledChanged: if (!enabled && menu.visible) menu.close()
    onSongChanged: if (menu.visible) menu.close()

    Menu {
        id: menu
        objectName: "lyricsSourceMenu"
        popupType: Popup.Item
        width: 224
        x: root.width - width
        y: root.below ? root.height + 8 : -height - 8
        margins: 8
        padding: 7
        topPadding: 37
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        transformOrigin: root.below ? Item.TopRight : Item.BottomRight
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 120 }
            NumberAnimation { property: "scale"; from: 0.95; to: 1; duration: 180; easing.type: Easing.OutCubic }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; to: 0; duration: 95 }
        }

        background: PopupSurface {
            accent: root.accentColor

            Text {
                x: 18
                y: 12
                text: root.canChooseSource ? qsTr("Lyrics source") : qsTr("Lyrics settings")
                color: root.secondaryText
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
        }

        Instantiator {
            model: root.canChooseSource ? [{id: "", name: qsTr("Automatic")}].concat(root.providers) : []
            onObjectAdded: (index, item) => menu.insertItem(index, item)
            onObjectRemoved: (index, item) => menu.removeItem(item)

            delegate: MenuItem {
                id: option
                required property var modelData
                readonly property bool selected: OrchardLyrics.selectedProvider === modelData.id
                readonly property bool automatic: modelData.id === ""
                objectName: "lyricsSource_" + modelData.id
                text: modelData.name
                checked: selected
                implicitHeight: automatic && detail.visible ? 51 : 36
                horizontalPadding: 11
                indicator: null
                arrow: null
                onTriggered: {
                    OrchardLyrics.selectProvider(modelData.id);
                    root.chosen();
                }

                background: Rectangle {
                    radius: 11
                    color: option.selected ? Qt.alpha(root.accentColor, option.highlighted ? 0.23 : 0.15)
                                           : option.highlighted ? "#18ffffff" : "transparent"
                    Behavior on color { ColorAnimation { duration: 110 } }
                }

                contentItem: RowLayout {
                    spacing: 8
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: option.text
                            color: option.selected ? root.accentColor : root.primaryText
                            font.pixelSize: 13
                            font.weight: option.selected ? Font.DemiBold : Font.Medium
                            elide: Text.ElideRight
                        }
                        Text {
                            id: detail
                            Layout.fillWidth: true
                            visible: option.automatic && option.selected && root.sourceName.length > 0
                            text: qsTr("Using %1").arg(root.sourceName)
                            color: root.secondaryText
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                    }
                    LucideIcon {
                        visible: option.selected
                        Layout.preferredWidth: 16
                        Layout.preferredHeight: 16
                        name: "check"
                        color: root.accentColor
                    }
                }
            }
        }

        MenuSeparator {
            visible: root.canChooseSource
            height: visible ? implicitHeight : 0
            horizontalPadding: 10
            verticalPadding: 5
            contentItem: Rectangle { implicitHeight: 1; color: "#26ffffff" }
        }

        LyricsTranslateBar {
            accentColor: root.accentColor
            primaryText: root.primaryText
            secondaryText: root.secondaryText
            onTriggered: {
                OrchardTranslation.enabled = checked;
                if (checked)
                    root.chosen();
            }
        }

        MenuItem {
            id: retry
            objectName: "retryLyricsTranslation"
            visible: OrchardTranslation.enabled && OrchardTranslation.status === "failed"
            enabled: visible
            height: visible ? implicitHeight : 0
            implicitHeight: 34
            horizontalPadding: 11
            text: qsTr("Try translating again")
            onTriggered: OrchardTranslation.retry()
            background: Rectangle {
                radius: 11
                color: retry.highlighted ? "#18ffffff" : "transparent"
            }
            contentItem: Text {
                text: retry.text
                color: root.accentColor
                font.pixelSize: 12
                font.weight: Font.DemiBold
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
}
