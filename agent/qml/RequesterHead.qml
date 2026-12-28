// Who asked (core/requester): the app, terminal, agent or unit by its human name and icon, then its process and
// pid, then the desktop / package / unit id in small type. A slot that did not resolve is left out. 未验证 marks a
// name the asking program could have made up (an AppImage mount, /tmp, a deleted binary). Every string is shown as
// plain text: it comes from the requesting process.
//   RequesterHead { who: info.who || ({}) }
import QtQuick
import QtQuick.Layouts
import HxUi

RowLayout {
    id: root
    property var who: ({})
    readonly property string name: who.name || ""
    readonly property string process: who.process || ""
    readonly property string pidText: who.pid ? String(who.pid) : ""
    readonly property string sub: [name !== "" ? [process, pidText].filter(s => s !== "").join(" ") : pidText,
                                   who.id || ""].filter(s => s !== "").join(" · ")
    visible: name !== "" || process !== ""
    spacing: Theme.space2
    Layout.fillWidth: true

    Avatar {
        visible: root.name !== ""
        source: root.who.icon || ""
        name: root.name
        size: 32
        round: false
        Layout.alignment: Qt.AlignTop
    }
    ColumnLayout {
        spacing: 1
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        RowLayout {
            spacing: Theme.space1
            Layout.fillWidth: true
            Text {
                text: root.name !== "" ? root.name : root.process
                textFormat: Text.PlainText
                color: Theme.foreground
                font.pixelSize: Theme.fontLarge
                font.weight: Font.DemiBold
                font.family: root.name !== "" ? Theme.fontSans : Theme.fontMono
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Accessible.name: "发起者 " + text
            }
            Badge {
                visible: root.who.unverified === true
                text: "未验证"
                tone: "warning"
                iconName: "triangle-alert"
            }
        }
        Text {
            visible: text !== ""
            text: root.sub
            textFormat: Text.PlainText
            color: Theme.mutedForeground
            font.pixelSize: Theme.fontCaption
            font.family: Theme.fontMono
            elide: Text.ElideMiddle
            Layout.fillWidth: true
            Layout.minimumWidth: 0
        }
        Text {
            visible: root.who.unverified === true && text !== ""
            text: root.who.trustNote || ""
            textFormat: Text.PlainText
            color: Theme.warning
            font.pixelSize: Theme.fontCaption
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }
}
