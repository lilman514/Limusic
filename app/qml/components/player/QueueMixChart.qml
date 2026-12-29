// SPDX-License-Identifier: AGPL-3.0-or-later
import QtQuick

// The playback cursor moves separately from the static measurements.
Canvas {
    id: graph
    required property Item decks
    readonly property var bins: decks.dataSet
    readonly property bool layered: decks.stemExchange
    readonly property bool curves: decks.hasFaders
    readonly property real focusAt: Math.max(0, Math.min(1, decks.anchor))
    readonly property color blue: decks.currentColor
    readonly property color red: decks.nextColor
    x: decks.plotX
    width: decks.plotWidth
    height: layered ? 44 : curves ? 84 : 72
    onBinsChanged: requestPaint()
    onFocusAtChanged: requestPaint()
    onCurvesChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onVisibleChanged: if (visible) requestPaint()

    onPaint: {
        const c = getContext("2d")
        c.clearRect(0, 0, width, height)
        if (!visible || !bins || !bins.shared?.length || width < 1) return
        const dx = width / bins.shared.length
        const mid = height / 2
        const ink = "#d8e7ff"
        c.lineCap = "round"
        c.lineJoin = "round"

        // Only bins containing simultaneous audio light up between the decks.
        const overlap = c.createLinearGradient(0, 0, 0, height)
        overlap.addColorStop(0, Qt.alpha(blue, .055))
        overlap.addColorStop(.49, Qt.alpha(ink, .135))
        overlap.addColorStop(1, Qt.alpha(red, .055))
        c.fillStyle = overlap
        for (let i = 0; i < bins.shared.length; ++i) {
            if (bins.shared[i] <= 0) continue
            c.globalAlpha = bins.shared[i] / 100
            const x = Math.round(i * dx)
            c.fillRect(x, 1, Math.round((i + 1) * dx) - x, height-2)
        }
        c.globalAlpha = 1

        const wave = (values, color, y) => {
            const light = c.createLinearGradient(0, y - 11, 0, y + 11)
            light.addColorStop(0, Qt.lighter(color, 1.17))
            light.addColorStop(.47, color)
            light.addColorStop(1, Qt.darker(color, 1.22))
            c.fillStyle = Qt.alpha(color, .17)
            c.fillRect(0, y, width, 1)
            c.strokeStyle = light
            c.lineWidth = Math.max(1, Math.min(3.1, dx * .60))
            c.beginPath()
            for (let i = 0; i < values.length; ++i) {
                const value = values[i]
                if (value < 1) continue
                const half = Math.max(.35, .094 * value)
                const x = (i + .5) * dx
                c.moveTo(x, y - half)
                c.lineTo(x, y + half)
            }
            c.stroke()
        }
        wave(bins.outgoing, blue, 12)
        wave(bins.incoming, red, height-12)
        if (layered) return

        const dot = (x, y, col, size) => {
            c.beginPath()
            c.fillStyle = col
            c.arc(x, y, size, 0, 2 * Math.PI)
            c.fill()
        }
        const curve = (points, color) => {
            const y = gain => height - 29 - (height - 58) * gain / 100
            c.beginPath()
            c.moveTo(0, y(points[0]))
            for (let i = 0; i < points.length; ++i)
                c.lineTo((i + .5) * dx, y(points[i]))
            c.lineTo(width, y(points[points.length - 1]))
            c.lineWidth = 5
            c.strokeStyle = Qt.alpha(color, .11)
            c.stroke()
            c.lineWidth = 1.7
            c.strokeStyle = color
            c.stroke()
        }
        if (curves) {
            curve(bins.outGain, blue)
            curve(bins.inGain, red)
        } else {
            // A single cue joins the two decks at its actual timestamp.
            const x = Math.min(width - 3, Math.max(3, focusAt * width))
            for (const dir of [-1,1]) {
                const color = dir < 0 ? blue : red
                const side = dir < 0 ? 0 : width
                const r = Math.min(11, Math.abs(x-side))
                c.strokeStyle = Qt.alpha(color,.74)
                c.lineWidth = 1.45
                c.beginPath()
                c.moveTo(side, mid + dir*8)
                c.lineTo(x+dir*r, mid + dir*8)
                c.bezierCurveTo(x+dir*r*.38,mid+dir*8, x+dir*r*.46,mid, x,mid)
                c.stroke()
            }
            dot(x, mid, Qt.alpha(ink,.17), 7)
            dot(x, mid, "#101a23", 4.3)
            dot(x, mid, ink, 2.6)
        }
    }
}
