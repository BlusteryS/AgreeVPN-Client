import QtQuick
import QtQuick.Controls

Button {
    id: control
    property string symbol
    property real labelWidth: 0
    readonly property real naturalWidth: label.implicitWidth
    property bool secondary: false
    implicitHeight: 56
    padding: 0
    implicitWidth: 250
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    background: Rectangle {
        radius: 16
        color: control.secondary ? (control.down ? "#293d59" : control.hovered ? "#243753" : "#1a2a42") : (control.down ? "#215dc9" : control.hovered ? "#488fff" : "#3079f5")
        border.color: control.visualFocus ? "#e4f2ff" : control.secondary ? "#31455f" : "#5297ff"
        Behavior on color {
            ColorAnimation {
                duration: 110
            }
        }
    }
    contentItem: Item {
        Row {
            anchors.centerIn: parent
            spacing: 12
            Image {
                visible: control.symbol.length > 0
                source: visible ? "qrc:/assets/" + control.symbol + ".svg" : ""
                sourceSize: Qt.size(48, 48)
                width: 24
                height: 24
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                id: label
                width: Math.max(control.labelWidth, implicitWidth)
                anchors.verticalCenter: parent.verticalCenter
                text: control.text
                color: "#ffffff"
                font.pixelSize: 16
                font.weight: Font.DemiBold
            }
        }
    }
}
