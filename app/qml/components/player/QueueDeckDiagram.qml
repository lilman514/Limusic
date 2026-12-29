// SPDX-License-Identifier: AGPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: decks
    required property Item mixer
    objectName: "queueDeckWaveform"
    visible: mixer.showDiagram
    Layout.fillWidth: true
    Layout.minimumWidth: 0
    Layout.preferredHeight: chartHeight + 24
    readonly property real plotX: width > 280 ? 68 : stemExchange ? 64 : 56
    readonly property real plotWidth: Math.max(0, width - plotX)
    readonly property real laneTop: graph.height + 5
    readonly property real laneHeight: 28
    readonly property real chartHeight: stemExchange ? laneTop + lanes.length * laneHeight : graph.height
    readonly property var lanes: {
        if (!stemExchange) return []
        const result = []
        let off = -1, on = -1
        for (const c of stemCues) {
            if (c.kind === "out") off = c.time
            else if (c.kind === "in") on = c.time
            else result.push({label: c.label, outAt: c.time, inAt: c.time, kind: c.kind})
        }
        if (off >= 0 || on >= 0) result.push({label: qsTr("Vocals"), outAt: off, inAt: on, kind: "voice"})
        return result.sort((a,b) => (a.outAt < 0 ? a.inAt : a.outAt) - (b.outAt < 0 ? b.inAt : b.outAt))
    }
    readonly property var dataSet: mixer.diagram
    readonly property bool hasFaders: dataSet?.outGain?.length === 72 && dataSet?.inGain?.length === 72
    readonly property real duration: Math.max(.1, OrchardPlayback.mixDuration)
    readonly property real exchange: visible ? dataSet.exchange / duration : 0
    readonly property bool reply: dataSet?.method === "vocal_reply"
    readonly property bool hasInsert: reply || dataSet?.method === "hook_tease" || dataSet?.method === "drum_tease"
    readonly property string handoff: (hasInsert ? dataSet.baseMethod : dataSet?.method) || ""
    readonly property bool melody: handoff === "melody_swap"
    readonly property bool remix: handoff === "live_remix" || melody
    readonly property bool hybrid: handoff === "live_remix" && dataSet?.hybrid === true
    readonly property bool looping: interludeBars > 0 && dataSet.loopBeats > 0
    readonly property int vocalShift: hybrid || looping ? dataSet.vocalShift || 0 : 0
    readonly property string pitchLabel: {
        if (!vocalShift) return ""
        const amount = (vocalShift > 0 ? "+" : "") + vocalShift
        return Math.abs(vocalShift) === 1 ? qsTr("%1 semitone").arg(amount) : qsTr("%1 semitones").arg(amount)
    }
    readonly property bool relay: handoff === "percussion_relay"
    readonly property string tradePart: dataSet?.method === "stem_exchange" ? dataSet.tradePart || "" : ""
    readonly property int interludeBars: dataSet?.method === "stem_exchange" ? (dataSet.interludeBeats || 0) / 4 : 0
    readonly property bool trade: !interludeBars && (tradePart === "drums" || tradePart === "music")
    readonly property real tradeAt: tradePart ? dataSet[tradePart + "At"] : -1
    readonly property string section: interludeBars ? "interlude" : trade ? "trade" : remix ? "remix"
        : relay ? "preview" : hasInsert ? "reply" : ""
    readonly property real rangeFrom: section ? dataSet[section + "From"] ?? -1 : -1
    readonly property real rangeTo: section ? dataSet[section + "To"] ?? -1 : -1
    readonly property bool hasRange: visible && rangeFrom >= 0 && rangeFrom < rangeTo && rangeTo <= duration + .001
    readonly property bool stemExchange: (handoff === "stem_exchange" || remix || relay)
        && dataSet.drumsAt >= 0 && dataSet.musicAt >= 0
    readonly property bool fromCurrent: looping || (remix && dataSet?.remixOutgoing === true)
    readonly property bool incomingVocal: remix && !melody && dataSet?.remixOutgoing === false
    readonly property color currentColor: "#5db1ff"
    readonly property color nextColor: "#ff7075"
    readonly property color insertColor: fromCurrent ? currentColor : nextColor
    readonly property string tradeCaption: !trade ? "" : qsTr("Next %1 s").arg(rangeFrom.toFixed(1))
        + "\u2003<font color='" + currentColor + "'>" + qsTr("Current %1 s").arg(rangeTo.toFixed(1)) + "</font>\u2003"
        + qsTr("Next %1 s").arg(tradeAt.toFixed(1))
    readonly property string insertLabel: {
        if (!hasRange) return ""
        if (looping) return (width < 320 ? qsTr("Loop + next vocal · %1 bars")
                                         : qsTr("Current instrumental under next vocal · %1 bars")).arg(interludeBars)
        if (interludeBars) return qsTr("Next drums under current lead · %1 bars").arg(interludeBars)
        if (trade) return tradePart === "drums" ? qsTr("Next drums take over") : qsTr("Next music takes over")
        if (melody) {
            if (fromCurrent) return qsTr("Current melody over next groove")
            return dataSet.remixOutgoing === false ? qsTr("Next melody over current groove") : qsTr("Melody swap")
        }
        if (vocalShift && width < 310)
            return fromCurrent ? qsTr("Current vocal over next") : qsTr("Next vocal over current")
        if (fromCurrent) return qsTr("Current vocal over next instrumental")
        if (incomingVocal) return qsTr("Next vocal over current music")
        if (remix) return qsTr("Live remix")
        if (relay) return qsTr("High percussion preview")
        if (dataSet.method === "drum_tease") return qsTr("Drum preview")
        if (!reply) return qsTr("Hook preview")
        if (dataSet.lyricLink === 1) return qsTr("Vocal reply · Shared word")
        if (dataSet.lyricLink === 2) return qsTr("Vocal reply · Question and answer")
        return qsTr("Vocal reply")
    }
    readonly property var stemCues: {
        if (!stemExchange || hasFaders) return []
        const cues = []
        const add = (time, label, kind) => {
            if (typeof time === "number" && time >= 0 && time <= duration + .001)
                cues.push({time, label, kind})
        }
        add(dataSet.drumsAt, qsTr("Drums"), "drums")
        add(dataSet.exchange, qsTr("Bass"), "bass")
        add(dataSet.musicAt, melody ? qsTr("Melody") : qsTr("Music"), "music")
        add(dataSet.leadSwap, qsTr("Vocal out"), "out")
        add(dataSet.vocalIn, incomingVocal ? qsTr("Main vocal") : qsTr("Vocal in"), "in")
        return cues.sort((a,b) => a.time - b.time)
    }
    readonly property string dropTime: {
        if (!(dataSet?.dropAt >= 0)) return ""
        const seconds = Math.round(dataSet.dropAt)
        return Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0")
    }
    readonly property string eventText: {
        if (!visible || !dataSet) return ""
        const time = t => qsTr("%1 s").arg(t.toFixed(1))
        if (probe.visible) {
            const i=Math.min(71, Math.floor(probe.ratio*72))
            const what=dataSet.shared[i]>0 ? qsTr("Both songs") :
                       dataSet.outgoing[i]===0 && dataSet.incoming[i]===0 ? qsTr("Quiet") :
                       dataSet.outgoing[i] >= dataSet.incoming[i] ? qsTr("Current louder") : qsTr("Next louder")
            return time(probe.ratio*duration) + "  ·  " + what
        }
        if (hasRange) return insertLabel
        if (stemExchange && stemCues.length > 0) {
            const now = mixCursor.progress * duration
            const c = stemCues.find(x => x.time >= now - .24)
            if (!c) return qsTr("Next track takes over")
            if (c.kind === "in") return qsTr("Next vocal at %1").arg(time(c.time))
            if (c.kind === "out") return qsTr("Vocal out at %1").arg(time(c.time))
            return qsTr("%1 swap at %2").arg(c.label).arg(time(c.time))
        }
        const at = time(anchor*duration)
        if (hasFaders) return qsTr("Faders cross at %1").arg(at)
        if (vocals && dataSet.vocalIn >= 0 && Math.abs(dataSet.vocalIn-dataSet.leadSwap) > .1 && width >= 266)
            return qsTr("Vocals out %1 · in %2").arg(at).arg(time(dataSet.vocalIn))
        if (vocals) return qsTr("Vocal out at %1").arg(at)
        if (handoff === "drum_bridge") return qsTr("Drums switch at %1").arg(at)
        if (handoff === "beat_cut") return qsTr("Beat cut at %1").arg(at)
        if (handoff === "eq_sweep") return qsTr("EQ handoff at %1").arg(at)
        return qsTr("%1 handoff at %2").arg(cue).arg(at)
    }
    readonly property string cue: {
        switch (stemExchange ? "stem_exchange" : handoff) {
        case "beat_cut": return qsTr("Cut")
        case "stem_exchange":
        case "bass_trade": return qsTr("Bass")
        case "drum_bridge": return qsTr("Drums")
        case "vocal_bridge":
        case "vocal_carry": return qsTr("Vocals")
        case "eq_sweep": return qsTr("EQ")
        default: return qsTr("Blend")
        }
    }
    readonly property bool vocals: (handoff === "vocal_carry" || handoff === "vocal_bridge") && dataSet.leadSwap >= 0
    readonly property real anchor: {
        if (vocals) return dataSet.leadSwap / duration
        if (hasFaders) {
            for (let i=1; i<72; ++i) {
                const a=dataSet.outGain[i-1]-dataSet.inGain[i-1]
                const b=dataSet.outGain[i]-dataSet.inGain[i]
                if (a>0 && b<=0) return (i-.5 + a/(a-b))/72
            }
        }
        return exchange
    }
    Accessible.role: Accessible.StaticText
    Accessible.name: [eventText, ToolTip.text].filter(Boolean).join(". ")
    ToolTip.text: !visible ? "" : mixer.detail
        + (stemExchange ? qsTr("\nBlue blocks show the current song, red the next. Dim blocks are turned down.") : "")
        + (hasFaders ? qsTr("\nCurves show each fader. Shading marks where both songs are audible together.") : "")
        + (hasRange ? qsTr("\n%1 · %2–%3 s").arg(insertLabel)
            .arg(rangeFrom.toFixed(2)).arg(rangeTo.toFixed(2)) : "")
        + (trade ? qsTr("\nThe current part returns until the final swap at %1 s.").arg(tradeAt.toFixed(2)) : "")
        + (vocalShift ? qsTr("\nVocal pitch %1").arg(pitchLabel) : "")
        + (incomingVocal ? qsTr("\nThe vocal starts before the backing changes.") : "")
        + (relay ? qsTr("\nThe current drums return after the preview.") : "")
        + (hasInsert && hasRange && dataSet.replySource >= 0 && dataSet.replySource <= duration
            ? qsTr("\nSource cue at %1 s in this mix").arg(dataSet.replySource.toFixed(2)) : "")
        + qsTr("\n%1 s continuously · %2 s total").arg(dataSet.longest.toFixed(1)).arg(duration.toFixed(1))
        + (stemExchange && dataSet.beats > 0 ? qsTr("\nStaged mix · %1 beats").arg(dataSet.beats) : "")
        + (stemExchange ? "\n" + stemCues.map(c => qsTr("%1 %2 s").arg(c.label).arg(c.time.toFixed(1))).join(" · ")
            : qsTr("\nHandoff at %1 s").arg(dataSet.exchange.toFixed(1)))
        + (!stemExchange && dataSet.vocalIn >= 0 && dataSet.leadSwap >= 0
            ? (incomingVocal ? qsTr("\nVocal out at %1 s · Main entry at %2 s") : qsTr("\nVocal out at %1 s · Vocal in at %2 s"))
                .arg(dataSet.leadSwap.toFixed(1)).arg(dataSet.vocalIn.toFixed(1)) : "")
        + (dropTime ? qsTr("\nDrop at %1 in the next track").arg(dropTime) : "")
        + (dataSet.tempoRamp ? qsTr("\nTempo changes gradually during the mix") : "")
    ToolTip.visible: diagramHover.hovered && (!stemExchange || diagramHover.point.position.y < graph.height)
    ToolTip.delay: 420
    HoverHandler { id: diagramHover }
    Rectangle {
        id: probe
        readonly property real ratio: Math.max(0,Math.min(1,(diagramHover.point.position.x - decks.plotX) / Math.max(1,decks.plotWidth)))
        visible: !decks.hasRange && !mixer.active && diagramHover.hovered &&
                 diagramHover.point.position.x >= decks.plotX && diagramHover.point.position.y < graph.height
        x: decks.plotX + ratio * Math.max(0,decks.plotWidth-1)
        z: 2
        width: 1
        height: decks.chartHeight
        color: "#b3f4fbff"
    }

    component DeckKey: Text {
        font.pixelSize: 11
        font.weight: Font.DemiBold
        verticalAlignment: Text.AlignVCenter
    }
    DeckKey {
        objectName: "queueCurrentKey"
        text: qsTr("Current")
        color: decks.currentColor
        y: 12 - height/2
    }
    DeckKey {
        objectName: "queueNextKey"
        text: qsTr("Next")
        color: decks.nextColor
        y: graph.height - 12 - height/2
    }
    Rectangle {
        objectName: "queueInsertRange"
        visible: decks.hasRange
        x: decks.plotX + (visible ? Math.min(1,decks.rangeFrom/decks.duration)*decks.plotWidth : 0)
        y: decks.fromCurrent ? 0 : graph.height - 24
        width: visible ? Math.max(0,decks.plotX + Math.min(1,decks.rangeTo/decks.duration)*decks.plotWidth - x) : 0
        height: 24
        radius: 4
        color: Qt.alpha(decks.insertColor, .18)
        Repeater {
            model: Math.max(0, decks.interludeBars - 1)
            Rectangle {
                required property int index
                x: Math.round(parent.width * (index + 1) / Math.max(1, decks.interludeBars))
                width: 1
                height: parent.height
                color: Qt.alpha(decks.insertColor, .38)
            }
        }
        Rectangle {
            y: decks.fromCurrent ? 0 : parent.height-2
            width: parent.width
            height: 2
            radius: 1
            color: decks.insertColor
        }
    }
    RowLayout {
        visible: decks.hasRange
        y: decks.chartHeight + 6
        width: parent.width
        spacing: 4
        Text {
            id: description
            objectName: "queueRemixCaption"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: decks.trade ? decks.tradeCaption : decks.insertLabel
            textFormat: decks.trade ? Text.StyledText : Text.PlainText
            horizontalAlignment: decks.trade ? Text.AlignHCenter : Text.AlignLeft
            elide: Text.ElideRight
            color: decks.insertColor
            font.pixelSize: 11
            font.weight: Font.Medium
        }
        Text {
            objectName: "queueVocalPitch"
            visible: decks.vocalShift !== 0
            text: decks.pitchLabel
            font.pixelSize: 11
            font.features: { "tnum": 1 }
            color: decks.looping ? decks.nextColor : decks.insertColor
        }
        Text {
            visible: !decks.trade && decks.width >= (decks.vocalShift ? decks.looping ? 460 : 390 : 335)
            text: qsTr("%1–%2 s").arg(decks.rangeFrom.toFixed(1)).arg(decks.rangeTo.toFixed(1))
            color: mixer.panel.secondaryText
            font.pixelSize: 11
            font.features: { "tnum": 1 }
        }
    }

    QueueMixChart { id: graph; decks: parent }
    Repeater {
        model: decks.lanes
        delegate: QueueStemLane { decks: parent; cursor: mixCursor }
    }
    RowLayout {
        visible: !decks.hasRange
        y: decks.chartHeight + 5
        width: parent.width
        spacing: 8
        Text {
            objectName: "queueHandoffExplanation"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: decks.eventText
            font.pixelSize: 11
            font.weight: Font.Medium
            elide: Text.ElideRight
            color: mixer.panel.primaryText
        }
        Text {
            text: decks.dropTime ? qsTr("Next drop %1").arg(decks.dropTime) : qsTr("%1 s total").arg(decks.duration.toFixed(1))
            color: mixer.panel.secondaryText
            font.pixelSize: 11
            font.features: { "tnum": 1 }
        }
    }
    Item {
        id: mixCursor
        objectName: "queueMixPlayhead"
        visible: mixer.active
        readonly property real progress: mixer.active ? Math.min(1, Math.max(0, OrchardPlayback.crossfadeProgress)) : 0
        x: decks.plotX + Math.min(decks.plotWidth-2, progress*decks.plotWidth)
        width: 2
        height: decks.chartHeight
        Behavior on x { SmoothedAnimation { duration: 80; velocity: -1 } }
        Rectangle { anchors.fill: parent; color: "#f6fcff"; radius: 1 }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: -3
            width: 6; height: 6; radius: 3
            color: "white"
            Rectangle { anchors.centerIn: parent; width: 12; height: 12; radius: 6; color: "#3cffffff" }
        }
        Repeater {
            model: decks.hasFaders && mixCursor.visible ? [decks.dataSet.outGain, decks.dataSet.inGain] : []
            Rectangle {
                required property int index
                required property var modelData
                readonly property real gain: modelData[Math.min(71, Math.floor(mixCursor.progress * 72))] / 100
                x: -3
                y: graph.height - 33 - (graph.height - 58) * gain
                width: 8; height: 8; radius: 4
                color: index ? decks.nextColor : decks.currentColor
                border.color: "#f6fcff"
            }
        }
    }
}
