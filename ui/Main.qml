import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 420
    height: 680
    minimumWidth: 340
    minimumHeight: 480
    visible: true
    title: "AgreeVPN"
    color: "#0c1424"
    palette.windowText: "#f6f9ff"
    palette.highlight: "#3286ff"
    background: Rectangle {
        gradient: Gradient {
            GradientStop {
                position: 0
                color: "#101f37"
            }
            GradientStop {
                position: 0.62
                color: "#0d1729"
            }
            GradientStop {
                position: 1
                color: "#0b1321"
            }
        }
    }
    Item {
        id: frame
        width: Math.min(420, parent.width)
        height: Math.min(740, parent.height)
        anchors.centerIn: parent
        readonly property int gutter: width < 380 || height < 540 ? 16 : 24
        Text {
            id: brand
            anchors.top: parent.top
            anchors.topMargin: frame.gutter
            anchors.horizontalCenter: parent.horizontalCenter
            text: "AgreeVPN"
            color: "#f7faff"
            font.weight: Font.Bold
            font.pixelSize: 22
            font.letterSpacing: -0.5
        }
        Loader {
            anchors {
                top: brand.bottom
                bottom: parent.bottom
                left: parent.left
                right: parent.right
                margins: frame.gutter
            }
            sourceComponent: switch (updater.required ? "update" : account.page) {
            case "update":
                return updatePage;
            case "login":
                return login;
            case "link":
                return linkForm;
            case "code":
                return code;
            case "home":
                return home;
            case "error":
                return problem;
            default:
                return loading;
            }
        }
    }
    component Heading: Text {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        color: "#f7faff"
        font.pixelSize: frame.width < 380 ? 24 : 26
        font.weight: Font.Bold
        font.letterSpacing: -0.7
        wrapMode: Text.WordWrap
    }
    component Note: Text {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        color: "#a6bad6"
        font.pixelSize: 15
        lineHeight: 1.24
        wrapMode: Text.WordWrap
    }
    component Link: Button {
        Layout.alignment: Qt.AlignHCenter
        implicitHeight: 48
        flat: true
        contentItem: Text {
            text: parent.text
            color: "#88baff"
            font.pixelSize: 15
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 12
            color: parent.hovered || parent.visualFocus ? "#182b44" : "transparent"
        }
    }
    Component {
        id: loading
        Item {
            BusyIndicator {
                anchors.centerIn: parent
                running: true
            }
        }
    }
    Component {
        id: updatePage
        ColumnLayout {
            objectName: "updatePage"
            spacing: 12
            Item { Layout.fillHeight: true }
            Heading { text: "Обновление " + updater.version }
            Note { text: updater.message }
            BusyIndicator {
                Layout.alignment: Qt.AlignHCenter
                running: updater.busy && updater.progress < 0
                visible: running
            }
            ProgressBar {
                Layout.fillWidth: true
                visible: updater.busy && updater.progress >= 0
                to: 100
                value: updater.progress
                Accessible.name: updater.progress + "%"
            }
            Item { Layout.fillHeight: true }
            PrimaryButton {
                Layout.fillWidth: true
                visible: !updater.busy
                text: "Установить"
                onClicked: updater.retry()
            }
            Link {
                text: "Скачать вручную"
                visible: !updater.busy
                onClicked: updater.openRelease()
            }
        }
    }
    Component {
        id: login
        ColumnLayout {
            spacing: 0
            Item {
                Layout.fillHeight: true
            }
            Image {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(240, frame.height * 0.35, frame.height - 386)
                Layout.minimumHeight: 48
                source: "qrc:/assets/shield.svg"
                sourceSize: Qt.size(720, 520)
                fillMode: Image.PreserveAspectFit
                mipmap: true
            }
            Heading {
                text: "Добро пожаловать"
                Layout.topMargin: 16
            }
            Note {
                text: "Войдите в свой аккаунт AgreeVPN"
                Layout.topMargin: 8
            }
            Item {
                Layout.fillHeight: true
                Layout.minimumHeight: 12
            }
            PrimaryButton {
                id: telegramButton
                Layout.fillWidth: true
                labelWidth: Math.max(naturalWidth, vkButton.naturalWidth)
                text: "Войти через Telegram"
                symbol: "telegram"
                onClicked: account.login("telegram")
            }
            PrimaryButton {
                id: vkButton
                Layout.fillWidth: true
                Layout.topMargin: 12
                labelWidth: telegramButton.labelWidth
                text: "Войти через ВКонтакте"
                symbol: "vk"
                secondary: true
                onClicked: account.login("vk")
            }
            Link {
                objectName: "linkLogin"
                text: "Подключить по ссылке"
                Layout.topMargin: 4
                onClicked: account.showLinkForm()
            }
        }
    }
    Component {
        id: linkForm
        ColumnLayout {
            spacing: 12
            Item {
                Layout.fillHeight: true
            }
            Heading {
                text: "Вход по ссылке"
            }
            Note {
                text: "Вставьте личную или семейную ссылку на подписку AgreeVPN."
            }
            TextField {
                id: address
                objectName: "subscriptionUrl"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredHeight: 56
                Layout.topMargin: 4
                leftPadding: 16
                rightPadding: pasteButton.width + 12
                placeholderText: "Ссылка на подписку"
                placeholderTextColor: "#a6bad6"
                Accessible.name: placeholderText
                echoMode: TextInput.Password
                inputMethodHints: Qt.ImhHiddenText | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                font.pixelSize: 15
                color: "#f7faff"
                selectByMouse: true
                clip: true
                onAccepted: if (submit.enabled) submit.clicked()
                background: Rectangle {
                    radius: 16
                    color: "#192a42"
                    border.color: address.activeFocus ? "#5297ff" : "#31455f"
                }
                Link {
                    id: pasteButton
                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalPadding: 12
                    text: address.length ? "Очистить" : "Вставить"
                    onClicked: {
                        if (address.length)
                            address.clear()
                        else
                            address.paste()
                    }
                }
            }
            Note {
                visible: text.length > 0
                color: "#ffa9ab"
                text: account.error
                font.pixelSize: 14
            }
            PrimaryButton {
                id: submit
                objectName: "linkSubmit"
                Layout.fillWidth: true
                enabled: address.text.trim().length > 0
                opacity: enabled ? 1 : 0.5
                text: "Войти"
                onClicked: {
                    Qt.inputMethod.hide()
                    account.loginByLink(address.text)
                }
            }
            Link {
                text: "Другой способ входа"
                onClicked: account.cancel()
            }
            Item {
                Layout.fillHeight: true
            }
        }
    }
    Component {
        id: code
        ColumnLayout {
            spacing: frame.height < 550 ? 8 : 12
            property string provider: account.provider === "telegram" ? "Telegram" : "ВКонтакте"
            Item {
                Layout.fillHeight: true
            }
            Heading {
                text: "Вход через " + parent.provider
            }
            Note {
                text: "Откройте бота и отправьте ему код.\nПосле подтверждения вы войдёте автоматически."
            }
            Button {
                id: digits
                Layout.fillWidth: true
                implicitHeight: 80
                property bool copied: false
                Accessible.name: "Скопировать код"
                background: Rectangle {
                    radius: 18
                    color: "#192d48"
                    border.color: digits.visualFocus ? "#fff" : "#30486a"
                }
                contentItem: Text {
                    text: digits.copied ? "Код скопирован" : account.code
                    color: "white"
                    font.pixelSize: digits.copied ? 18 : 34
                    font.letterSpacing: digits.copied ? 0 : 6
                    font.weight: Font.DemiBold
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                Timer {
                    id: hint
                    interval: 1300
                    onTriggered: digits.copied = false
                }
                onClicked: {
                    account.copyCode();
                    copied = true;
                    hint.restart();
                }
            }
            Note {
                text: account.error || "Нажмите на код, чтобы скопировать"
                font.pixelSize: 13
            }
            Item {
                Layout.fillHeight: true
            }
            PrimaryButton {
                Layout.fillWidth: true
                text: "Открыть " + parent.provider
                symbol: account.provider
                onClicked: account.openBot()
            }
            Link {
                text: "Другой способ входа"
                onClicked: account.cancel()
            }
        }
    }
    Component {
        id: problem
        ColumnLayout {
            spacing: 12
            Item {
                Layout.fillHeight: true
            }
            Heading {
                text: "Не удалось подключиться"
            }
            Note {
                text: account.error
            }
            Item {
                Layout.fillHeight: true
            }
            PrimaryButton {
                Layout.fillWidth: true
                text: "Повторить"
                onClicked: account.start()
            }
            Link {
                text: "Личный кабинет"
                onClicked: account.openAccount()
            }
            Link {
                text: "Сменить аккаунт"
                onClicked: account.logout()
            }
        }
    }
    Component {
        id: home
        Home {}
    }
}
