// SPDX-License-Identifier: AGPL-3.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Window
import QtQuick.Shapes
import QtQuick.Templates as T

Window {
    id: window
    objectName: "startupUpdate"
    title: qsTr("Limusic")
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    width: minimumWidth
    height: minimumHeight
    minimumWidth: Math.min(510, Screen.width - 32)
    maximumWidth: minimumWidth
    minimumHeight: 282
    maximumHeight: minimumHeight
    visible: true

    readonly property string phase: OrchardUpdates.state
    readonly property bool downloading: phase === "downloading" && OrchardUpdates.total > 0
    readonly property real fraction: downloading ? Math.max(0, Math.min(1, OrchardUpdates.downloaded / OrchardUpdates.total)) : 0
    readonly property bool canSkip: phase === "checking" || phase === "downloading" || phase === "staging"
    readonly property var hints: Qt.styleHints
    readonly property bool highContrast: hints.accessibility?.contrastPreference !== undefined
        && hints.accessibility.contrastPreference === Qt.ContrastPreference.HighContrast
    readonly property bool animate: visible && visibility !== Window.Minimized && !highContrast
        && (hints.accessibility?.motionPreference === undefined
            || hints.accessibility.motionPreference !== Qt.MotionPreference.ReducedMotion)

    onClosing: close => {
        close.accepted = false
        if (canSkip) OrchardUpdates.cancelDownload()
    }
    Shortcut {
        sequence: "Esc"
        enabled: window.canSkip
        onActivated: OrchardUpdates.cancelDownload()
    }

    FontLoader { id: typeface; source: "assets/fonts/SpaceGrotesk.ttf" }

    component Wash: Shape {
        id: wash
        anchors.fill: parent
        required property color tint
        required property real extent
        required property point start
        required property point finish
        required property int period
        property real drift: 0
        SequentialAnimation on drift {
            running: window.animate
            loops: Animation.Infinite
            NumberAnimation { to: 1; duration: wash.period; easing.type: Easing.InOutSine }
            NumberAnimation { to: 0; duration: wash.period; easing.type: Easing.InOutSine }
        }
        ShapePath {
            strokeWidth: -1
            fillGradient: RadialGradient {
                centerX: wash.width * (wash.start.x + wash.drift * (wash.finish.x - wash.start.x))
                centerY: wash.height * (wash.start.y + wash.drift * (wash.finish.y - wash.start.y))
                centerRadius: wash.width * wash.extent
                focalX: centerX
                focalY: centerY
                GradientStop { position: 0; color: wash.tint }
                GradientStop { position: 0.52; color: Qt.alpha(wash.tint, wash.tint.a * 0.42) }
                GradientStop { position: 1; color: Qt.alpha(wash.tint, 0) }
            }
            PathRectangle { width: wash.width; height: wash.height; radius: 18 }
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: 18
        color: window.highContrast ? "black" : "#0d1016"
        Item {
            anchors.fill: parent
            visible: !window.highContrast
            Wash { tint: "#9e7246a9"; extent: 0.56; start: Qt.point(0.05, 0); finish: Qt.point(0.24, 0.24); period: 4500 }
            Wash { tint: "#68922964"; extent: 0.40; start: Qt.point(0.5, -0.06); finish: Qt.point(0.3, 0.14); period: 3700 }
            Wash { tint: "#8132a590"; extent: 0.50; start: Qt.point(0.86, 0.37); finish: Qt.point(0.64, 0.08); period: 5400 }
            Wash { tint: "#887eac32"; extent: 0.35; start: Qt.point(1, -0.04); finish: Qt.point(0.80, 0.08); period: 4100 }
        }
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            border.color: window.highContrast ? "white" : "#36ffffff"
            gradient: Gradient {
                GradientStop { position: 0; color: "transparent" }
                GradientStop { position: 1; color: "#e8090c11" }
            }
        }
        DragHandler {
            target: null
            grabPermissions: PointerHandler.ApprovesTakeOverByAnything
            onActiveChanged: if (active) window.startSystemMove()
        }
    }

    Item {
        anchors.fill: parent
        anchors.margins: 30
        Image {
            id: logo
            width: 66
            height: width
            source: "assets/limusic.png"
            mipmap: true
        }
        Text {
            anchors.left: logo.right
            anchors.leftMargin: 14
            anchors.verticalCenter: logo.verticalCenter
            text: window.title
            font.family: typeface.name
            font.pixelSize: 43
            font.weight: Font.Bold
            font.letterSpacing: -1.6
            color: "#fffdf9"
        }
        Text {
            id: headline
            anchors.left: parent.left
            anchors.right: percentage.left
            anchors.rightMargin: 10
            anchors.bottom: track.top
            anchors.bottomMargin: 12
            font.family: typeface.name
            font.pixelSize: 20
            font.weight: Font.DemiBold
            color: "#f9f8f5"
            elide: Text.ElideRight
            text: {
                switch (window.phase) {
                case "downloading": return qsTr("Downloading Limusic %1").arg(OrchardUpdates.latestVersion)
                case "staging": return qsTr("Installing Limusic %1").arg(OrchardUpdates.latestVersion)
                case "checking": return qsTr("Checking for updates")
                default: return qsTr("Opening Limusic")
                }
            }
        }
        Text {
            id: percentage
            anchors.right: parent.right
            anchors.baseline: headline.baseline
            font.family: typeface.name
            font.pixelSize: 16
            font.weight: Font.Medium
            color: "#c9ffe3"
            text: window.downloading ? qsTr("%1%").arg(Math.floor(window.fraction * 100)) : ""
        }
        Rectangle {
            id: track
            objectName: "startupProgress"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: skip.top
            anchors.bottomMargin: 24
            height: 6
            radius: 3
            color: "#37ffffff"
            Accessible.role: Accessible.ProgressBar
            Accessible.name: headline.text
            Accessible.description: percentage.text

            Rectangle {
                height: track.height
                radius: track.radius
                width: track.width * (window.downloading ? window.fraction : 1)
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: "#ddff83" }
                    GradientStop { position: 1; color: "#62e6bf" }
                }
                opacity: window.downloading ? 1 : pulse
                property real pulse: 0.68
                SequentialAnimation on pulse {
                    running: window.animate && !window.downloading
                    loops: Animation.Infinite
                    NumberAnimation { to: 0.26; duration: 750; easing.type: Easing.InOutSine }
                    NumberAnimation { to: 0.96; duration: 750; easing.type: Easing.InOutSine }
                }
            }
        }
        Text {
            anchors.left: parent.left
            anchors.right: skip.left
            anchors.rightMargin: 12
            anchors.verticalCenter: skip.verticalCenter
            text: window.downloading ? qsTr("%1 of %2 MB").arg((OrchardUpdates.downloaded / 1048576).toFixed(1))
                .arg((OrchardUpdates.total / 1048576).toFixed(1)) : qsTr("Installed version %1").arg(OrchardUpdates.currentVersion)
            font.family: typeface.name
            font.pixelSize: 14
            color: window.highContrast ? "white" : "#c5c7d2"
            elide: Text.ElideRight
        }
        T.Button {
            id: skip
            objectName: "startupSkip"
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            width: Math.min(parent.width * 0.55, label.implicitWidth + 34)
            height: 40
            hoverEnabled: true
            focusPolicy: Qt.StrongFocus
            enabled: window.canSkip
            text: qsTr("Skip update")
            Accessible.name: text
            onClicked: OrchardUpdates.cancelDownload()
            Keys.onReturnPressed: click()
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            contentItem: Text {
                id: label
                text: skip.text
                color: "#f9f8f5"
                font.family: typeface.name
                font.pixelSize: 14
                font.weight: Font.Medium
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
            background: Rectangle {
                color: skip.down ? "#12ffffff" : skip.hovered ? "#29ffffff" : "#18ffffff"
                border.color: skip.visualFocus ? "#ceffb1" : window.highContrast ? "white" : "#36ffffff"
                border.width: skip.visualFocus ? 2 : 1
                radius: 8
                Behavior on color { ColorAnimation { duration: 110 } }
            }
        }
    }
}
