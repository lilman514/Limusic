// SPDX-License-Identifier: AGPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import "../../views/playlist"

Button {
    id: root
    property bool compact: false
    readonly property bool running: Boolean(OrchardPlayback.djSessionActive)
    readonly property color accent: OrchardAppearance.accent
    objectName: "openDjSession"
    text: running ? (OrchardPlayback.djSessionFrozen ? qsTr("Auto Mix set") : qsTr("Auto Mix live"))
                  : compact ? qsTr("Auto Mix") : qsTr("Auto Mix session")
    implicitWidth: caption.implicitWidth + (compact ? 20 : 30)
    implicitHeight: compact ? 28 : 36
    hoverEnabled: true
    Accessible.name: qsTr("Auto Mix sessions and saved sets")
    ToolTip.visible: hovered
    ToolTip.delay: 450
    ToolTip.text: running ? qsTr("Save or end your Auto Mix session") : Accessible.name
    contentItem: Text {
        id: caption
        text: root.text
        color: root.running ? "#111610" : root.accent
        font.pixelSize: root.compact ? 12 : 13
        font.weight: Font.DemiBold
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        radius: root.compact ? 8 : 11
        color: root.running ? root.accent : Qt.alpha(root.accent, root.hovered ? 0.24 : 0.12)
        border.color: Qt.alpha(root.accent, root.visualFocus ? 1 : 0.22)
        Behavior on color { ColorAnimation { duration: 140 } }
    }
    Component { id: builder; DjPlaylistDialog {} }
    onClicked: builder.createObject(Overlay.overlay, { page: running ? "session" : "new" }).open()
}
