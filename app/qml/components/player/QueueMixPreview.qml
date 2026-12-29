// SPDX-License-Identifier: AGPL-3.0-or-later
import QtQuick
import ".."
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: preview
    required property Item panel
    readonly property var mix: OrchardPlayback.adaptiveMix
    readonly property bool active: OrchardPlayback.crossfadeActive
    readonly property bool liveDj: Boolean(OrchardPlayback.djSessionActive && !OrchardPlayback.djSessionFrozen)
    readonly property bool canChoose: Boolean(OrchardPlayback.djMixesAvailable) && !OrchardPlayback.djSessionActive
    readonly property bool djEnabled: canChoose && Boolean(OrchardPlayback.djMixes)
    property bool showTime: false
    readonly property bool paired: Boolean(mix.available && mix.hasPair && mix.mode === "adaptive"
        && (active || (OrchardPlayback.crossfadeEnabled && panel.queue.length)))
    readonly property bool planned: paired && Boolean(mix.ready) && mix.pairChoice === "auto"
        && Boolean(OrchardPlayback.renderedMix)
    readonly property bool djPlan: planned && mix.previewPair && (djEnabled || OrchardPlayback.djSessionActive)
    readonly property bool refining: djPlan && !active && !mix.locked && Boolean(mix.refining)
    readonly property string analyzing: refining ? mix.comparisonStage || "" : ""
    readonly property bool canJump: paired && !active && (planned || !mix.preparing) && OrchardPlayback.mixStart > 4
        && mix.pairChoice !== "full" && (!liveDj || (planned && mix.mixBpm > 0))
    readonly property color accent: panel.accentColor
    readonly property var diagram: planned && mix.previewPair ? mix.mixDiagram : null
    readonly property bool hasDiagram: Boolean(diagram && diagram.outgoing?.length === 72
        && diagram.incoming?.length === 72 && diagram.shared?.length === 72)
    readonly property bool showDiagram: hasDiagram && OrchardAppearance.showMixVisualizer
    readonly property real overlap: !planned ? -1 : mix.measuredOverlap >= 0 ? mix.measuredOverlap
                                   : hasDiagram ? diagram.overlap : -1
    readonly property string method: {
        if (mix.pairChoice === "full")
            return qsTr("Play this ending in full")
        if (mix.pairChoice === "short")
            return qsTr("Short fade")
        if (!planned)
            return mix.preparing && !active ? qsTr("Analyzing the next transition…") : qsTr("Short fade")
        return mix.mixStyle || qsTr("Crossfade")
    }
    readonly property string tempo: planned && mix.mixBpm > 0 ? qsTr("%1 BPM").arg(Math.round(mix.mixBpm)) : ""
    readonly property string sharedTime: overlap >= 0 ? qsTr("%1 s together").arg(overlap.toFixed(1)) : ""
    readonly property string detail: [method, tempo, sharedTime].filter(Boolean).join(" · ")
    visible: (canChoose || paired) && !OrchardConnect.controlling && (!liveDj || planned)
    spacing: 5

    component VisualizerToggle: Button {
        id: toggle
        objectName: "queueMixVisualizer"
        required property Item panel
        property bool compact: false
        visible: !OrchardConnect.controlling
        implicitWidth: compact ? 29 : label.implicitWidth + 38
        implicitHeight: 28
        padding: 0
        hoverEnabled: true
        checkable: true
        checked: OrchardAppearance.showMixVisualizer
        onToggled: OrchardAppearance.showMixVisualizer = checked
        Accessible.name: qsTr("Mix visualizer")
        Accessible.description: qsTr("Show waveforms and stem changes without changing playback.")
        ToolTip.visible: hovered
        ToolTip.delay: 360
        ToolTip.text: checked ? qsTr("Hide mix visualizer") : qsTr("Show mix visualizer")

        background: Rectangle {
            radius: 8
            color: Qt.alpha(toggle.checked ? toggle.panel.accentColor : toggle.panel.primaryText,
                            toggle.hovered ? .2 : toggle.checked ? .12 : .055)
            border.color: toggle.visualFocus ? toggle.panel.accentColor : "transparent"
        }
        contentItem: Item {
            LucideIcon {
                x: toggle.compact ? (parent.width - width) / 2 : 9
                anchors.verticalCenter: parent.verticalCenter
                width: 15
                height: 15
                name: "audio-lines"
                color: label.color
            }
            Text {
                id: label
                x: 29
                anchors.verticalCenter: parent.verticalCenter
                visible: !toggle.compact
                text: qsTr("Visualizer")
                color: toggle.checked ? toggle.panel.accentColor : toggle.panel.secondaryText
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
        }
    }

    component ActionButton: Button {
        id: action
        property bool selected: false
        property bool subtle: false
        property string hint: ""
        implicitHeight: 28
        implicitWidth: caption.implicitWidth + 16
        hoverEnabled: true
        Accessible.name: hint || text
        ToolTip.visible: hovered && hint.length > 0
        ToolTip.delay: 430
        ToolTip.text: hint
        background: Rectangle {
            radius: 7
            color: action.selected ? Qt.alpha(preview.accent, 0.16)
                   : action.down ? "#24ffffff" : action.hovered ? "#16ffffff" : action.subtle ? Qt.alpha(preview.panel.primaryText, .065) : "transparent"
            border.color: action.visualFocus ? preview.accent : "transparent"
            Behavior on color { ColorAnimation { duration: 130 } }
        }
        contentItem: Text {
            id: caption
            text: action.text
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.pixelSize: 11
            font.weight: action.selected ? Font.Bold : Font.Medium
            color: action.selected ? preview.accent : preview.panel.primaryText
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 5
        visible: preview.canChoose || OrchardPlayback.djSessionActive || preview.canJump || preview.showTime

        Switch {
            id: djToggle
            objectName: "queueDjMixes"
            visible: preview.canChoose
            text: qsTr("Auto Mix")
            checked: preview.djEnabled
            hoverEnabled: true
            padding: 0
            implicitWidth: switchCaption.implicitWidth + 8
            implicitHeight: 28
            onToggled: OrchardPlayback.djMixes = checked
            Accessible.name: text
            Accessible.description: qsTr("Match beats and swap stems when the songs fit. Keep the queue in order.")
            ToolTip.visible: hovered
            ToolTip.delay: 450
            ToolTip.text: Accessible.description
            background: Rectangle {
                radius: 7
                color: djToggle.hovered ? Qt.alpha(preview.accent, .08) : "transparent"
                border.color: djToggle.visualFocus ? preview.accent : "transparent"
            }
            contentItem: Text {
                id: switchCaption
                text: djToggle.text
                leftPadding: 47
                font.pixelSize: 12
                font.weight: Font.DemiBold
                color: djToggle.checked ? preview.accent : preview.panel.primaryText
                verticalAlignment: Text.AlignVCenter
            }
            indicator: Rectangle {
                implicitWidth: 32
                implicitHeight: 18
                x: 6
                y: (djToggle.height - height) / 2
                radius: 9
                color: djToggle.checked ? preview.accent : Qt.alpha(preview.panel.primaryText, .13)
                border.color: djToggle.checked ? "transparent" : Qt.alpha(preview.panel.primaryText, .28)
                Behavior on color { ColorAnimation { duration: 140 } }
                Rectangle {
                    width: 12; height: 12; radius: 6
                    y: 3
                    x: djToggle.checked ? 17 : 3
                    color: djToggle.checked ? "#10201c" : preview.panel.primaryText
                    Behavior on x { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                }
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            objectName: "queueMixClock"
            readonly property string clock: preview.showTime ? OrchardPlayback.mixLabel || "" : ""
            text: clock || (OrchardPlayback.djSessionActive ? qsTr("Auto Mix")
                  : preview.canChoose && !preview.canJump ? qsTr("Keeps queue order") : "")
            horizontalAlignment: preview.canJump ? Text.AlignHCenter : Text.AlignRight
            elide: Text.ElideRight
            color: clock || OrchardPlayback.djSessionActive ? preview.accent : preview.panel.secondaryText
            font.pixelSize: 11
            font.weight: clock || OrchardPlayback.djSessionActive ? Font.DemiBold : Font.Normal
            font.features: { "tnum": 1 }
        }
        ActionButton {
            objectName: "jumpToMix"
            text: qsTr("Jump to mix")
            visible: preview.canJump
            hint: preview.refining ? qsTr("Keep this mix and jump to four seconds before it starts")
                                   : qsTr("Seek to four seconds before the transition")
            onClicked: {
                if (!preview.canJump) return
                const start = OrchardPlayback.mixStart
                preview.mix.lockPlan()
                OrchardPlayback.seek(start - 4)
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: content.implicitHeight + (preview.showDiagram ? 20 : 0)
        visible: preview.paired
        radius: 14
        color: preview.showDiagram ? Qt.alpha("#04090f", .33) : "transparent"
        border.color: preview.showDiagram ? Qt.alpha(preview.panel.primaryText,.075) : "transparent"

        ColumnLayout {
            id: content
            x: preview.showDiagram ? 13 : 0
            y: preview.showDiagram ? 9 : 0
            width: Math.max(0, parent.width - 2*x)
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 8
                Text {
                    id: methodText
                    objectName: "queueMixDescription"
                    Layout.leftMargin: preview.showDiagram ? 0 : 6
                    Layout.minimumWidth: 0
                    Layout.maximumWidth: Math.max(0, content.width - 12 - (overrideButton.visible ? overrideButton.implicitWidth + 8 : 0))
                    text: preview.method
                    elide: Text.ElideRight
                    color: preview.planned || preview.active ? preview.panel.primaryText : preview.panel.secondaryText
                    font.pixelSize: preview.showDiagram && preview.width > 305 ? 15 : 13
                    font.weight: Font.Bold
                    Accessible.name: preview.detail
                    ToolTip.visible: detailHover.hovered
                    ToolTip.delay: 350
                    ToolTip.text: preview.planned
                        ? [preview.detail, preview.mix.status || preview.mix.explanation].filter(Boolean).join("\n")
                        : preview.mix.pairChoice === "auto" ? preview.mix.status : preview.detail
                    HoverHandler { id: detailHover }
                }
                TextMetrics {
                    id: stats
                    font: timingText.font
                    text: [preview.tempo, preview.sharedTime].filter(Boolean).join(" · ")
                }
                Text {
                    id: timingText
                    objectName: "queueMixTiming"
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 0
                    readonly property real available: content.width - methodText.implicitWidth - 10
                        - (overrideButton.visible ? overrideButton.implicitWidth + 8 : 0)
                    text: available >= stats.width || !preview.sharedTime ? stats.text : preview.sharedTime
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideRight
                    color: preview.panel.secondaryText
                    font.pixelSize: 11
                    font.features: { "tnum": 1 }
                }
                ActionButton {
                    id: overrideButton
                    subtle: true
                    implicitHeight: 23
                    objectName: "queueMixOverride"
                    visible: !preview.liveDj && !preview.active && preview.mix.previewPair
                    selected: preview.mix.pairChoice !== "auto"
                    text: preview.mix.pairChoice === "auto" ? qsTr("Auto") : preview.mix.pairChoice === "short"
                          ? qsTr("Short fade") : qsTr("Full ending")
                    hint: qsTr("This pair only. Cycle through auto, short fade and full ending.")
                    onClicked: {
                        const mode = preview.mix.pairChoice
                        preview.mix.pairChoice = mode === "auto" ? "short" : mode === "short" ? "full" : "auto"
                    }
                }
            }

            QueueDeckDiagram { id: decks; mixer: preview }

            Item {
                id: wave
                objectName: "queueSingleWaveform"
                visible: OrchardAppearance.showMixVisualizer && !preview.hasDiagram && preview.planned && preview.mix.previewPair && preview.mix.waveform.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: 23
                Layout.leftMargin: 6
                Layout.rightMargin: 6
                readonly property real split: preview.mix.bassSwap / Math.max(0.1, OrchardPlayback.mixDuration)
                Accessible.role: Accessible.StaticText
                Accessible.name: ToolTip.text
                ToolTip.text: preview.mix.explanation + (split > 0
                    ? qsTr(" · Bass handoff at %1 s").arg(preview.mix.bassSwap.toFixed(1)) : "")
                ToolTip.visible: waveHover.hovered
                ToolTip.delay: 230
                HoverHandler { id: waveHover }
                Repeater {
                    model: wave.visible ? preview.mix.waveform : []
                    Rectangle {
                        required property int index
                        required property real modelData
                        readonly property real stride: wave.width / 72
                        x: index * stride
                        width: Math.max(1, stride * 0.62)
                        height: Math.max(2, wave.height * modelData / 100)
                        anchors.verticalCenter: parent.verticalCenter
                        radius: 1.5
                        color: preview.accent
                        opacity: preview.active ? (index / 72 <= OrchardPlayback.crossfadeProgress ? 1 : 0.36)
                                                : 0.36 + index * 0.008
                    }
                }
                Rectangle {
                    visible: wave.split > 0
                    x: wave.split * wave.width
                    width: 2
                    height: parent.height
                    radius: 1
                    color: preview.panel.primaryText
                }
            }

            RowLayout {
                id: progress
                objectName: "queueMixProgress"
                visible: preview.djPlan
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.leftMargin: 1
                spacing: 6
                readonly property bool improved: preview.mix.refinementPass > 0
                readonly property string phase: preview.active
                    ? qsTr("%1 s into mix").arg((OrchardPlayback.crossfadeProgress * OrchardPlayback.mixDuration).toFixed(1))
                    : preview.mix.locked ? qsTr("Mix locked") : improved ? qsTr("Mix improved") : qsTr("Mix ready")
                readonly property string note: {
                    if (!preview.refining) return ""
                    switch (preview.analyzing) {
                    case "timing": return qsTr("Fine-tuning swaps")
                    case "loops": return qsTr("Testing loops")
                    case "phrases": return qsTr("Matching phrases")
                    case "stems": return qsTr("Checking stems")
                    default: return qsTr("Comparing mixes…")
                    }
                }
                Accessible.role: Accessible.StaticText
                Accessible.name: [phase, note].filter(Boolean).join(" · ")

                Item {
                    implicitWidth: 16
                    implicitHeight: 14
                    Row {
                        anchors.centerIn: parent
                        spacing: 2
                        height: 14
                        Repeater {
                            model: 4
                            Rectangle {
                                required property int index
                                width: 2
                                height: [5,11,9,5][index]
                                anchors.verticalCenter: parent.verticalCenter
                                color: index < 2 ? decks.currentColor : decks.nextColor
                                radius: 1
                                transform: Scale {
                                    id: pulse
                                    origin.y: 0.5 * [5,11,9,5][index]
                                    SequentialAnimation on yScale {
                                        running: progress.visible && preview.analyzing.length > 0
                                        loops: Animation.Infinite
                                        PauseAnimation { duration: 105 * index }
                                        NumberAnimation { from: 1; to: .32; duration: 285; easing.type: Easing.InOutSine }
                                        NumberAnimation { from: .32; to: 1; duration: 345; easing.type: Easing.InOutSine }
                                        PauseAnimation { duration: 105 * (3-index) }
                                        onRunningChanged: if (!running) pulse.yScale = 1
                                    }
                                }
                            }
                        }
                    }
                }
                Text {
                    objectName: "queueMixPhase"
                    text: progress.phase
                    color: preview.panel.primaryText
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }
                Text {
                    objectName: "queueMixNote"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: progress.note
                    elide: Text.ElideRight
                    color: preview.panel.secondaryText
                    font.pixelSize: 11
                }
                Text {
                    visible: decks.hasRange && (content.width >= 300 || !preview.refining)
                    text: decks.dropTime ? qsTr("Drop %1").arg(decks.dropTime) : qsTr("%1 s total").arg(decks.duration.toFixed(1))
                    font.pixelSize: 11
                    font.features: { "tnum": 1 }
                    color: preview.panel.secondaryText
                }
            }
        }
    }
}
