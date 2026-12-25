import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: picker
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(372, parent.width - 32)
    height: Math.min(parent.height - 48, topPadding + header.implicitHeight + body.spacing + list.contentHeight + bottomPadding)
    modal: true
    focus: true
    padding: 8
    objectName: "locationPicker"
    background: Rectangle {
        radius: 20
        color: "#17263c"
        border.color: "#354864"
    }
    contentItem: ColumnLayout {
        id: body
        spacing: 4
        RowLayout {
            id: header
            Layout.fillWidth: true
            Layout.leftMargin: 8
            spacing: 8
            Text {
                Layout.fillWidth: true
                objectName: "pickerHeading"
                id: heading
                text: "Локации"
                font.pixelSize: 20
                font.weight: Font.DemiBold
                color: "#f7faff"
            }
            Button {
                id: close
                Accessible.name: "Закрыть"
                implicitWidth: 48
                implicitHeight: heading.implicitHeight + 2 * header.Layout.leftMargin
                padding: 0
                onClicked: picker.close()
                background: Rectangle {
                    radius: 12
                    color: close.hovered || close.visualFocus ? "#233957" : "transparent"
                }
                contentItem: Item {
                    Repeater {
                        model: [45, -45]
                        Rectangle {
                            required property int modelData
                            anchors.centerIn: parent
                            width: 20
                            height: 2
                            radius: 1
                            rotation: modelData
                            color: "#b2c8e3"
                        }
                    }
                }
            }
        }
        ListView {
            id: list
            objectName: "pickerList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: account.locations
            currentIndex: account.selected
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: LocationRow {
                required property int index
                required property var modelData
                width: list.width
                location: modelData
                current: index === account.selected
                onClicked: {
                    picker.close();
                    if (index === account.selected)
                        return;
                    account.selected = index;
                    if (tunnel.state === "on")
                        account.activate(true);
                }
            }
        }
    }
    onOpened: list.positionViewAtIndex(account.selected, ListView.Contain)
}
