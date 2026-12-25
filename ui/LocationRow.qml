import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Button {
    id: row
    required property var location
    property bool summary: false
    property bool current: false
    implicitHeight: summary ? 72 : 52
    leftPadding: summary ? 16 : 8
    rightPadding: leftPadding
    verticalPadding: 0
    hoverEnabled: true
    Accessible.name: (summary ? "Локация, " : "") + (location?.title ?? "")
    background: Rectangle {
        radius: row.summary ? 16 : 12
        color: row.current ? "#21477b" : row.down ? "#293e5b" : row.hovered ? "#203650" : "transparent"
        border.color: row.visualFocus ? "#aacedf" : "transparent"
    }
    contentItem: RowLayout {
        spacing: 12
        Item {
            Layout.preferredWidth: 32
            Layout.preferredHeight: 32
            Image {
                anchors.centerIn: parent
                width: 32
                height: 24
                sourceSize: Qt.size(96, 72)
                source: row.location?.icon ?? ""
                mipmap: true
            }
            Text {
                anchors.centerIn: parent
                visible: !row.location?.icon
                text: row.location?.flag || "◎"
                color: "#b1c9eb"
                font.pixelSize: 22
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 4
            Text {
                visible: row.summary
                text: "Локация"
                color: "#a6bad6"
                font.pixelSize: 13
            }
            Text {
                objectName: "locationTitle"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: row.location?.title ?? ""
                textFormat: Text.PlainText
                color: "#f7faff"
                font.pixelSize: 16
                font.weight: row.summary || row.current ? Font.DemiBold : Font.Medium
                elide: Text.ElideRight
            }
        }
        Image {
            Layout.preferredWidth: 20
            Layout.preferredHeight: 20
            sourceSize: Qt.size(40, 40)
            source: row.summary ? "qrc:/assets/next.svg" : row.current ? "qrc:/assets/check.svg" : ""
        }
    }
}
