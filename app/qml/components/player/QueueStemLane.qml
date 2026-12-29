// SPDX-License-Identifier: AGPL-3.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

Item {
    id: lane
    required property Item decks
    required property Item cursor
    required property var modelData
    required property int index
    readonly property string part: modelData.kind
    objectName: "queueStem_" + part
    width: decks.width
    height: decks.laneHeight
    y: decks.laneTop + index * height

    readonly property var signalData: decks.dataSet?.stemRoll?.[part] ?? null
    readonly property bool measured: signalData !== null
    readonly property real leave: Math.min(1, Math.max(0, modelData.outAt / decks.duration))
    readonly property real enter: modelData.inAt < 0 ? 1 : Math.min(1, modelData.inAt / decks.duration)
    readonly property bool trading: decks.hasRange && part === decks.tradePart
    readonly property real take: trading ? Math.min(leave, decks.rangeFrom / decks.duration) : 0
    readonly property real back: trading ? Math.min(leave, decks.rangeTo / decks.duration) : 0
    readonly property bool previewPart: decks.hasRange && !trading && (
        (decks.hasInsert && part === (decks.dataSet.method === "drum_tease" ? "drums" : "voice")) ||
        ((decks.relay || (decks.interludeBars && !decks.looping)) && part === "drums") ||
        (decks.remix && part === (decks.melody ? "music" : "voice")))
    readonly property real from: previewPart ? decks.rangeFrom / decks.duration : take
    readonly property real to: previewPart ? decks.rangeTo / decks.duration : back
    readonly property bool highlighted: hover.hovered || activeFocus
    readonly property bool incoming: usesNext(cursor.progress)
    readonly property bool silent: !incoming && !usesCurrent(cursor.progress)
    readonly property bool changing: cursor.visible && marks.some(t => Math.abs(t - cursor.progress) * decks.duration < .32)
    readonly property var marks: {
        const points = trading ? [take,back,leave] : [leave,enter]
        return points.filter((t,i) => t>0 && t<1 && (!i || Math.abs(t-points[i-1])*decks.plotWidth > 3))
    }
    readonly property string detail: {
        const time = t => qsTr("%1 s").arg(t.toFixed(1))
        if (trading) return qsTr("Next %1   Current %2   Next %3")
            .arg(time(decks.rangeFrom)).arg(time(decks.rangeTo)).arg(time(decks.tradeAt))
        if (modelData.outAt < 0) return qsTr("In at %1").arg(time(modelData.inAt))
        if (modelData.inAt < 0) return qsTr("Out at %1").arg(time(modelData.outAt))
        if (modelData.outAt === modelData.inAt) return qsTr("Swap at %1").arg(time(modelData.outAt))
        return qsTr("Out %1   In %2").arg(time(modelData.outAt)).arg(time(modelData.inAt))
    }

    function usesNext(t) {
        if (t >= from && t < to) {
            return trading || !decks.fromCurrent
        }
        return modelData.inAt >= 0 && t >= enter
    }
    function usesCurrent(t) {
        if (t >= from && t < to) {
            if (trading) return false
            if (decks.fromCurrent) return true
        }
        return t < leave
    }
    function strength(next, t) {
        const on = next ? usesNext(t) : usesCurrent(t)
        if (!measured) return on ? 1 : 0
        const i = Math.max(0, Math.min(71, Math.floor(t * 72)))
        const level = (next ? signalData.inLevel[i] : signalData.outLevel[i]) / 100
        const gain = (next ? signalData.inGain[i] : signalData.outGain[i]) / 100
        return level * gain
    }

    activeFocusOnTab: true
    Accessible.role: Accessible.StaticText
    Accessible.name: modelData.label + ". " + detail
    Accessible.description: measured ? qsTr("Upper blocks show current activity. Lower blocks show next activity. Dim blocks are turned down.")
                                     : qsTr("Planned handoff. Blue is current, red is next.")
    ToolTip.text: modelData.label + "  ·  " + detail + "\n" + Accessible.description
    ToolTip.visible: hover.hovered || activeFocus
    ToolTip.delay: 340
    HoverHandler { id: hover }

    Rectangle {
        x: -4
        width: lane.width + 8
        height: lane.height
        radius: 4
        color: lane.highlighted ? "#10ffffff" : lane.changing ? "#0affffff" : "transparent"
        Behavior on color { ColorAnimation { duration: 125 } }
    }
    Shape {
        id: instrument
        visible: laneCaption.implicitWidth + 23 <= decks.plotX
        width: 13
        height: 14
        anchors.verticalCenter: parent.verticalCenter
        ShapePath {
            strokeWidth: 1.25
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            strokeColor: laneCaption.color
            fillColor: "transparent"
            PathSvg {
                path: {
                    switch (lane.part) {
                    case "voice": return "M4.2 4 A2.3 2.3 0 0 1 8.8 4 V6.5 A2.3 2.3 0 0 1 4.2 6.5 Z M1.9 6.5 A4.6 4.6 0 0 0 11.1 6.5 M6.5 11.1 V13"
                    case "drums": return "M1 5.5 Q6.5 2.7 12 5.5 V10 Q6.5 13.2 1 10 Z M1 5.5 Q6.5 8.2 12 5.5 M4 6.8 V11 M9 6.8 V11 M3 1 L6 4 M12 1 L9 4"
                    case "bass": return "M1 7 H2.4 L4.3 2.4 L6.7 11.6 L9 4.6 L10.5 7 H12"
                    default: return "M5 10.2 V3.5 L11.5 2 V8.6 M5 10.2 A1.9 1.65 0 1 0 1.2 10.2 A1.9 1.65 0 1 0 5 10.2 M11.5 8.6 A1.9 1.65 0 1 0 7.7 8.6 A1.9 1.65 0 1 0 11.5 8.6"
                    }
                }
            }
        }
    }
    Text {
        id: laneCaption
        anchors.verticalCenter: parent.verticalCenter
        x: instrument.visible ? 17 : 0
        width: decks.plotX - 6 - x
        text: lane.modelData.label
        elide: Text.ElideRight
        color: lane.highlighted || lane.changing ? decks.mixer.panel.primaryText :
               !cursor.visible ? decks.mixer.panel.secondaryText : lane.silent ? Qt.alpha(decks.mixer.panel.secondaryText,.6) :
               lane.incoming ? decks.nextColor : decks.currentColor
        Behavior on color { ColorAnimation { duration: 115 } }
        font.pixelSize: 11
        font.weight: Font.Medium
    }
    Item {
        x: decks.plotX
        width: decks.plotWidth
        height: lane.height
        clip: true
        Rectangle {
            objectName: lane.objectName + "_trade"
            visible: lane.trading
            x: lane.take * parent.width
            width: Math.max(0, lane.back - lane.take) * parent.width
            y: parent.height - 2
            height: 1
            color: decks.nextColor
            opacity: .8
        }

        Canvas {
            id: roll
            objectName: lane.objectName + "_roll"
            anchors.fill: parent
            readonly property real seconds: decks.duration
            readonly property real bpm: decks.mixer.mix.mixBpm || 0
            readonly property real origin: decks.exchange
            readonly property var row: lane.signalData
            readonly property var boundaries: [lane.leave, lane.enter, lane.from, lane.to]
            onRowChanged: requestPaint()
            onBoundariesChanged: requestPaint()
            onSecondsChanged: requestPaint()
            onBpmChanged: requestPaint()
            onOriginChanged: requestPaint()
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onVisibleChanged: if (visible) requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.clearRect(0,0,width,height)
                if (!visible || width < 5) return
                const beat = bpm > 0 ? 60 / (bpm * seconds) : 1/16
                const ticks = Math.max(1, Math.ceil(4 / (width*beat)))
                const start = Math.floor(-origin / (beat*4))*4
                const end = Math.ceil((1-origin) / beat)
                const yMid = height / 2
                c.fillStyle = "#09ffffff"
                c.fillRect(0,0,width,height-1)
                for (let n=start; n<=end; ++n) {
                    const x = Math.round((origin+n*beat)*width)
                    if (n%4 === 0) {
                        c.fillStyle = "#19ffffff"
                        c.fillRect(x,0,1,height-1)
                    } else if (beat*width >= 8) {
                        c.fillStyle = "#0bffffff"
                        c.fillRect(x,0,1,height-1)
                    }
                }
                const draw = (next, color) => {
                    const levels = row ? (next ? row.inLevel : row.outLevel) : null
                    const gains = row ? (next ? row.inGain : row.outGain) : null
                    const step = beat * ticks
                    const stops = [0,1,...boundaries.filter(v => v>0 && v<1)]
                    for (let t=origin+Math.floor(-origin/step)*step; t<1; t+=step)
                        if (t>0 && !boundaries.some(x => Math.abs(t-x)*width<2.5)) stops.push(t)
                    stops.sort((a,b) => a-b)
                    const blocks = []
                    for (let j=1; j<stops.length; ++j) {
                        const a=stops[j-1], b=stops[j], mid=(a+b)/2
                        if ((b-a)*width < .6) continue
                        const on = next ? lane.usesNext(mid) : lane.usesCurrent(mid)
                        let volume=0, gain=0
                        if (row) {
                            const lo=Math.max(0,Math.floor(a*72)), hi=Math.min(72,Math.ceil(b*72))
                            let weight=0
                            for (let k=lo; k<hi; ++k) {
                                const w = Math.min(b*72,k+1)-Math.max(a*72,k)
                                volume += w * levels[k]
                                gain += w * gains[k]
                                weight += w
                            }
                            volume = Math.round(volume / weight)
                            gain = gain / (100 * weight)
                        } else {
                            volume = 60
                            gain = on ? 1 : 0
                        }
                        if (volume < 4) continue
                        const band = Math.min(3, Math.floor(volume/25))
                        const last = blocks[blocks.length-1]
                        const beats = lane.part === "drums" ? 1 : lane.part === "bass" ? 2 : 4
                        if (last && last.end===a && last.on===on && last.band===band &&
                            Math.abs(last.gain-gain)<.14 && b-last.start<=beats*beat+.0001) {
                            last.end=b
                        } else {
                            blocks.push({start:a, end:b, on, band, gain, volume})
                        }
                    }
                    c.fillStyle=color
                    for (const block of blocks) {
                        const x=Math.round(block.start*width)
                        const w=Math.max(1,Math.round(block.end*width)-x-1)
                        const y=(next ? yMid : 0) + 8 - block.band*2
                        const audible = Math.sqrt(block.gain) * (.55+.45*block.volume/100)
                        c.globalAlpha=Math.min(1, .135 + audible*(block.on ? 1.12 : .66))
                        c.beginPath()
                        c.roundedRect(x,y,w,4.5,Math.min(w/2,1.2),1.2)
                        c.fill()
                    }
                    c.globalAlpha=1
                }
                draw(false,decks.currentColor)
                draw(true,decks.nextColor)
            }
        }
        Repeater {
            model: lane.marks
            Rectangle {
                required property real modelData
                x: Math.max(0, Math.min(parent.width - width, Math.round(modelData*parent.width)-1))
                y: 3
                height: parent.height-6
                width: 1
                radius: .5
                color: lane.highlighted || lane.changing ? "#ffffff" : "#a9e2eeff"
            }
        }
        Rectangle {
            visible: cursor.visible
            width: Math.max(0, cursor.x - decks.plotX)
            height: parent.height
            color: "#3002070c"
        }
    }

    Repeater {
        model: cursor.visible ? 2 : 0
        Rectangle {
            required property int index
            x: decks.plotX-6
            y: (index+.5)*lane.height/2 - height/2
            width: 3
            height: 3 + 5*lane.strength(index===1,cursor.progress)
            radius: 1.5
            color: index ? decks.nextColor : decks.currentColor
            opacity: .18 + .82*Math.sqrt(lane.strength(index===1,cursor.progress))
            Behavior on height { NumberAnimation { duration: 75 } }
            Behavior on opacity { NumberAnimation { duration: 75 } }
        }
    }
}
