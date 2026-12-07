// The camera window (expose.pen, page "Camera"): the live picture fills it;
// a dark see-through strip along the bottom holds the last photo, the
// shutter and the switch between the front and back cameras; a round 1x/2x
// toggle floats above the shutter where there is a telephoto. No text but a
// brief toast when something fails, and "No camera found" without one.
import QtQuick
import QtQuick.Shapes
import QtMultimedia
import Omacam

Window {
    id: window
    // The whole screen to start with (the compositor maximizes it anyway).
    width: Screen.width > 0 ? Screen.width : 414
    height: Screen.height > 0 ? Screen.height : 872
    visible: true
    color: "black"
    title: "Camera"

    // The strip's own height, and the home indicator's strip below it on
    // phones with rounded screens (taller than 2:1, as the iPhone XR).
    readonly property int stripHeight: 120
    readonly property int homeInset: height / Math.max(1, width) > 2 ? 20 : 0
    readonly property color scrim: "#8c000000"

    VideoOutput {
        id: picture
        anchors.fill: parent
        visible: controller.available && !controller.demo && !controller.software
        fillMode: VideoOutput.PreserveAspectCrop
        orientation: controller.rotation
        mirrored: controller.mirrored
    }

    // Where Qt Quick draws on the CPU, a VideoOutput draws nothing: the
    // worker's pictures, turned already, mirrored here.
    FrameItem {
        id: frame
        anchors.fill: parent
        visible: controller.available && !controller.demo && controller.software
        transform: Scale {
            origin.x: frame.width / 2
            xScale: controller.mirrored ? -1 : 1
        }
    }

    Component.onCompleted: controller.attach(picture, frame)

    // OMACAM_DEMO: a stand-in picture for screenshots without a camera.
    Rectangle {
        anchors.fill: parent
        visible: controller.demo
        gradient: Gradient {
            GradientStop { position: 0; color: controller.front ? "#6b5a4e" : "#7fa6c9" }
            GradientStop { position: 0.55; color: controller.tele ? "#8a7a3a" : "#c9a45a" }
            GradientStop { position: 1; color: "#2f4a2f" }
        }
    }

    Text {
        anchors.centerIn: parent
        visible: controller.ready && !controller.available
        text: "No camera found"
        textFormat: Text.PlainText
        color: Theme.sec
        font.family: Theme.font
        font.pixelSize: 14
    }

    Rectangle {
        id: strip
        visible: controller.available
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: window.stripHeight + window.homeInset
        color: window.scrim

        Item {
            id: row
            anchors { left: parent.left; right: parent.right; top: parent.top }
            height: window.stripHeight

            // The last photo; a tap opens it in the image viewer.
            Rectangle {
                id: thumbnail
                x: 32
                anchors.verticalCenter: parent.verticalCenter
                width: 48
                height: 48
                color: "transparent"
                border.color: "white"
                border.width: 2
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 2
                    visible: photo.status !== Image.Ready
                    gradient: Gradient {
                        GradientStop { position: 0; color: "#6b6e78" }
                        GradientStop { position: 1; color: "#3a3c43" }
                    }
                }
                Image {
                    id: photo
                    anchors.fill: parent
                    anchors.margins: 2
                    source: controller.lastPhoto
                    sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    cache: false
                }
                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -8
                    onClicked: controller.openLastPhoto()
                }
            }

            Item {
                id: shutter
                anchors.centerIn: parent
                width: 72
                height: 72
                opacity: controller.busy ? 0.6 : 1
                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: "transparent"
                    border.color: "white"
                    border.width: 4
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: 58
                    height: 58
                    radius: width / 2
                    color: "white"
                    scale: shutterArea.pressed ? 0.88 : 1
                    Behavior on scale { NumberAnimation { duration: 80 } }
                }
                MouseArea {
                    id: shutterArea
                    anchors.fill: parent
                    onClicked: controller.takePhoto()
                }
            }

            Rectangle {
                id: switchButton
                visible: controller.canSwitch
                anchors { right: parent.right; rightMargin: 32; verticalCenter: parent.verticalCenter }
                width: 48
                height: 48
                radius: width / 2
                color: Qt.rgba(Theme.fg.r, Theme.fg.g, Theme.fg.b, switchArea.pressed ? 0.35 : 0.2)
                // lucide refresh-cw, 20 pt, white.
                Shape {
                    anchors.centerIn: parent
                    width: 24
                    height: 24
                    scale: 20 / 24
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: "white"
                        strokeWidth: 2
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        joinStyle: ShapePath.RoundJoin
                        PathSvg { path: "M3 12a9 9 0 0 1 9-9 9.75 9.75 0 0 1 6.74 2.74L21 8 M21 3v5h-5 M21 12a9 9 0 0 1-9 9 9.75 9.75 0 0 1-6.74-2.74L3 16 M8 16H3v5" }
                    }
                }
                MouseArea {
                    id: switchArea
                    anchors.fill: parent
                    anchors.margins: -8
                    onClicked: controller.switchCamera()
                }
            }
        }
    }

    // 1x / 2x: the main and the telephoto back lens.
    Rectangle {
        visible: controller.available && controller.hasTele && !controller.front
        anchors { horizontalCenter: parent.horizontalCenter; bottom: strip.top; bottomMargin: 12 }
        width: 36
        height: 36
        radius: width / 2
        color: window.scrim
        Text {
            anchors.centerIn: parent
            text: controller.tele ? "2×" : "1×"
            textFormat: Text.PlainText
            color: "white"
            font.family: Theme.font
            font.pixelSize: 12
            font.bold: true
        }
        MouseArea {
            anchors.fill: parent
            anchors.margins: -6
            onClicked: controller.toggleLens()
        }
    }

    // A failure, briefly.
    Rectangle {
        id: toast
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 16 }
        width: Math.min(toastText.implicitWidth + 28, window.width - 32)
        height: toastText.implicitHeight + 16
        radius: height / 2
        color: window.scrim
        opacity: 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
        Text {
            id: toastText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, window.width - 60)
            textFormat: Text.PlainText
            color: "white"
            font.family: Theme.font
            font.pixelSize: 13
            elide: Text.ElideRight
        }
        Timer {
            id: toastTimer
            interval: 2500
            onTriggered: toast.opacity = 0
        }
        Connections {
            target: controller
            function onToast(text) {
                toastText.text = text
                toast.opacity = 1
                toastTimer.restart()
            }
        }
    }
}
