// SPDX-License-Identifier: AGPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import ".."

FocusScope {
    id: root
    property bool canopy: false
    readonly property var pair: OrchardPlayback.djSessionTransition || ({})
    readonly property string transitionId: pair.id || ""
    readonly property int rating: pair.vote || 0
    readonly property var factors: pair.factors || ({})
    readonly property bool saved: rating > 0 || Object.keys(factors).length > 0
    readonly property bool compact: width < 340 || (parent && parent.height < 380)
    readonly property real inset: compact ? 13 : 19
    readonly property int rowHeight: compact ? 27 : 34
    readonly property color accent: OrchardAppearance.accent
    readonly property var categories: [
        { key: "", title: qsTr("Overall"), hint: qsTr("How did the whole transition sound?") },
        { key: "timing", title: qsTr("Timing"), hint: qsTr("Did the changes land on beat and at the right moment?") },
        { key: "energy", title: qsTr("Energy"), hint: qsTr("Did the mix keep its momentum?") },
        { key: "vocals", title: qsTr("Vocals"), hint: qsTr("Did the voices come in and out naturally?") },
        { key: "blend", title: qsTr("Stem blend"), hint: qsTr("How smoothly did the instruments and voices fit together?") }
    ]
    property bool showing: false
    onTransitionIdChanged: {
        showing = transitionId.length > 0
        if (dismiss.running) dismiss.restart()
    }
    Timer {
        id: dismiss
        interval: 25000
        running: root.showing && !noticeHover.hovered && !root.activeFocus
        onTriggered: root.showing = false
    }
    HoverHandler { id: noticeHover }
    Keys.onEscapePressed: showing = false
    z: 12
    width: parent ? Math.max(0, Math.min(parent.width - 36, 384)) : 0
    height: header.height + 5 * rowHeight + (compact ? 10 : 18)
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.bottom
    anchors.bottomMargin: Math.min(canopy ? 22 : 98, Math.max(0, parent ? parent.height - height - 6 : 0)) - 8 * (1 - opacity)
    opacity: showing && transitionId.length > 0 ? 1 : 0
    visible: opacity > 0
    enabled: showing && transitionId.length > 0
    Behavior on opacity { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

    PopupSurface { anchors.fill: parent }
    Item {
        id: header
        width: parent.width
        height: root.compact ? 52 : 65
        Text {
            id: title
            x: root.inset
            y: root.compact ? 8 : 14
            width: Math.max(0, closeButton.x - x - 5)
            elide: Text.ElideRight
            text: qsTr("Rate this mix")
            font.pixelSize: 15
            font.weight: Font.DemiBold
            color: "white"
        }
        Text {
            x: title.x + title.contentWidth + 10
            anchors.baseline: title.baseline
            width: Math.max(0, closeButton.x - x - 3)
            visible: root.saved
            text: qsTr("Saved locally")
            elide: Text.ElideRight
            color: root.accent
            font.pixelSize: 11
        }
        Text {
            x: root.inset
            y: title.y + title.height + 3
            width: Math.max(0, parent.width - 2 * x)
            elide: Text.ElideMiddle
            textFormat: Text.PlainText
            text: root.pair.from && root.pair.to ? root.pair.from.title + "  →  " + root.pair.to.title : ""
            font.pixelSize: 12
            color: "#b8c0b9"
        }
        Button {
            id: closeButton
            objectName: "dismissDjRating"
            width: 28
            height: 28
            x: root.width - width - 8
            y: root.compact ? 4 : 9
            hoverEnabled: true
            focusPolicy: Qt.TabFocus
            padding: 6
            Accessible.name: qsTr("Dismiss mix rating")
            onClicked: root.showing = false
            background: Rectangle {
                radius: 8
                color: closeButton.hovered ? "#22ffffff" : "transparent"
                border.color: closeButton.visualFocus ? root.accent : "transparent"
            }
            contentItem: LucideIcon { name: "x"; color: closeButton.hovered ? "white" : "#b8c0b9" }
        }
    }

    Repeater {
        id: rows
        model: root.categories
        Item {
            id: line
            required property var modelData
            required property int index
            readonly property string factor: modelData.key
            readonly property int rating: factor ? (root.factors[factor] || 0) : root.rating
            property int hoveredStar: 0
            property int focusedStar: 0
            readonly property int preview: hoveredStar || focusedStar || rating
            x: root.inset
            y: header.height + index * height + (index ? (root.compact ? 4 : 7) : 0)
            width: Math.max(0, root.width - 2 * x)
            height: root.rowHeight

            function rate(score) {
                if (factor) OrchardPlayback.rateDjFactor(root.transitionId, factor, score)
                else OrchardPlayback.rateDjTransition(score)
                if (dismiss.running) dismiss.restart()
            }
            function focusScore(column) {
                choices.itemAt(Math.max(0, Math.min(4, column))).forceActiveFocus(Qt.TabFocusReason)
            }
            Rectangle {
                width: parent.width
                height: 1
                y: parent.height + (root.compact ? 1 : 3)
                color: "#24ffffff"
                visible: !line.factor
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, stars.x - 3)
                text: line.modelData.title
                font.pixelSize: root.compact ? 12 : 13
                font.weight: line.factor ? Font.Medium : Font.DemiBold
                color: line.factor ? "#e2e8e4" : "white"
                elide: Text.ElideRight
                HoverHandler { id: labelHover }
                ToolTip.visible: labelHover.hovered
                ToolTip.delay: 400
                ToolTip.text: line.modelData.hint
            }
            Row {
                id: stars
                anchors.right: parent.right
                Repeater {
                    id: choices
                    model: 5
                    Button {
                        id: star
                        required property int index
                        readonly property int score: index + 1
                        readonly property bool selected: line.rating === score
                        readonly property bool filled: line.preview >= score
                        objectName: "djRating" + line.factor + score
                        width: Math.min(39, Math.floor(line.width * .60 / 5))
                        height: line.height
                        padding: 0
                        hoverEnabled: true
                        focusPolicy: Qt.TabFocus
                        Accessible.name: qsTr("%1, %2 out of 5").arg(line.modelData.title).arg(score)
                        Accessible.checkable: true
                        Accessible.checked: selected
                        Accessible.description: selected ? qsTr("Press again to clear your rating") : line.modelData.hint
                        onHoveredChanged: {
                            if (hovered) line.hoveredStar = score
                            else if (line.hoveredStar === score) line.hoveredStar = 0
                        }
                        onVisualFocusChanged: {
                            if (visualFocus) line.focusedStar = score
                            else if (line.focusedStar === score) line.focusedStar = 0
                        }
                        onClicked: line.rate(selected ? 0 : score)
                        Keys.onPressed: event => {
                            if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                                line.focusScore(index + (event.key === Qt.Key_Left ? -1 : 1))
                            } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                                const row = line.index + (event.key === Qt.Key_Up ? -1 : 1)
                                rows.itemAt(Math.max(0, Math.min(rows.count - 1, row))).focusScore(index)
                            } else if (event.key >= Qt.Key_1 && event.key <= Qt.Key_5) {
                                const n = event.key - Qt.Key_0
                                line.focusScore(n - 1)
                                line.rate(n)
                            } else if (event.key === Qt.Key_Backspace || event.key === Qt.Key_Delete) {
                                line.rate(0)
                            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                if (!event.isAutoRepeat) star.click()
                            } else return
                            event.accepted = true
                        }
                        background: Rectangle {
                            radius: 8
                            color: star.hovered ? Qt.alpha(root.accent, .11) : "transparent"
                            border.color: star.visualFocus ? root.accent : "transparent"
                            Behavior on color { ColorAnimation { duration: 100 } }
                        }
                        contentItem: Item {
                            Canvas {
                                anchors.centerIn: parent
                                width: 22
                                height: 22
                                readonly property color ink: star.filled ? root.accent : "#b8c0b9"
                                readonly property bool filled: star.filled
                                scale: (root.compact ? .84 : .95) * (star.down ? .90 : star.hovered || star.visualFocus ? 1.12 : 1)
                                Behavior on scale { NumberAnimation { duration: 130; easing.type: Easing.OutCubic } }
                                onInkChanged: requestPaint()
                                onFilledChanged: requestPaint()
                                onPaint: {
                                    const ctx = getContext("2d")
                                    ctx.clearRect(0, 0, width, height)
                                    ctx.strokeStyle = ink
                                    ctx.fillStyle = ink
                                    ctx.lineWidth = 1.6
                                    ctx.lineJoin = "round"
                                    ctx.beginPath()
                                    for (let i = 0; i < 10; ++i) {
                                        const a = i * Math.PI / 5
                                        const r = i % 2 ? 5.1 : 9.6
                                        const x = 11 + r * Math.sin(a)
                                        const y = 11.5 - r * Math.cos(a)
                                        if (i === 0) ctx.moveTo(x, y)
                                        else ctx.lineTo(x, y)
                                    }
                                    ctx.closePath()
                                    if (filled) ctx.fill()
                                    ctx.stroke()
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
