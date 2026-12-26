import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: home
    spacing: 8
    readonly property bool off: tunnel.state === "off"
    readonly property bool online: tunnel.state === "on"
    readonly property color accent: online ? "#30e1b4" : "#438eff"
    Item {
        Layout.fillHeight: true
    }
    Button {
        id: power
        Layout.preferredWidth: Math.min(224, home.height * 0.40)
        Layout.preferredHeight: Layout.preferredWidth
        padding: 0
        Layout.alignment: Qt.AlignHCenter
        Accessible.name: home.off ? "Подключить" : "Отключить"
        onClicked: home.off ? account.activate() : tunnel.stop()
        background: Rectangle {
            radius: width / 2
            color: Qt.alpha(home.accent, 0.04)
            border.color: Qt.alpha(home.accent, 0.16)
            Rectangle {
                anchors.centerIn: parent
                width: parent.width * 0.84
                height: width
                radius: width / 2
                color: Qt.alpha(home.accent, 0.13)
                border.color: power.visualFocus ? "#ffffff" : Qt.alpha(home.accent, 0.35)
                Rectangle {
                    anchors.centerIn: parent
                    width: parent.width * 0.8
                    height: width
                    radius: width / 2
                    border.color: Qt.lighter(home.accent, 1.3)
                    gradient: Gradient {
                        GradientStop {
                            position: 0
                            color: power.hovered ? Qt.lighter(home.accent, 1.18) : home.accent
                        }
                        GradientStop {
                            position: 1
                            color: home.online ? "#008e85" : "#204fc8"
                        }
                    }
                    Image {
                        anchors.centerIn: parent
                        width: parent.width * 0.43
                        height: width
                        source: "qrc:/assets/power.svg"
                        sourceSize: Qt.size(144, 144)
                    }
                }
            }
        }
        contentItem: Item {
            visible: !home.off && !home.online
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 10
                height: 10
                radius: 5
                color: home.accent
            }
            RotationAnimator on rotation {
                from: 0
                to: 360
                duration: 1400
                loops: Animation.Infinite
                running: !home.off && !home.online
            }
        }
    }
    Text {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        color: home.online ? home.accent : "white"
        font.pixelSize: home.width < 320 ? 21 : 24
        font.weight: Font.Bold
        text: ({
                "on": "Подключено",
                "off": "Не подключено",
                "offline": "Ожидание сети",
                "retry": "Восстанавливаем VPN",
                "connecting": "Подключение"
            })[tunnel.state]
    }
    Text {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        color: tunnel.error ? "#ffa9ab" : home.online && tunnel.warning ? "#ffd28c" : "#a6bad6"
        font.pixelSize: 14
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText
        text: tunnel.error || (home.off ? "Нажмите, чтобы подключиться" : home.online ? (tunnel.warning || "Нажмите, чтобы отключиться") : "Нажмите, чтобы отменить")
    }
    Item {
        Layout.fillHeight: true
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 132
        radius: 16
        color: "#192a42"
        border.color: "#2c415f"
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            LocationRow {
                id: selector
                objectName: "selector"
                Layout.fillWidth: true
                summary: true
                location: account.locations[account.selected]
                enabled: home.off || home.online
                onClicked: picker.open()
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                implicitHeight: 1
                color: "#2d425e"
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.leftMargin: 16
                Layout.rightMargin: 8
                spacing: 12
                Item {
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    Image {
                        anchors.centerIn: parent
                        source: "qrc:/assets/user.svg"
                        width: 24
                        height: 24
                        sourceSize: Qt.size(48, 48)
                    }
                }
                Text {
                    objectName: "accountName"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: account.label
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: "#c5d6ec"
                    font.pixelSize: 15
                }
                Button {
                    id: logout
                    text: "Выйти"
                    implicitHeight: 48
                    horizontalPadding: 8
                    verticalPadding: 0
                    onClicked: account.logout()
                    background: Rectangle {
                        radius: 12
                        color: logout.hovered || logout.visualFocus ? "#233957" : "transparent"
                    }
                    contentItem: Text {
                        objectName: "logoutLabel"
                        text: logout.text
                        color: "#91bfff"
                        font.pixelSize: 15
                        font.weight: Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
    }
    LocationPicker {
        id: picker
    }
}
