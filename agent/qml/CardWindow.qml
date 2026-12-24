// The side card stack: sized to its cards, newest at the bottom next to the screen corner
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as QQC
import HxUi

Window {
    id: win
    property bool forceVisible: false
    readonly property int pad: Theme.space3
    readonly property int cardWidth: 392
    readonly property int maxHeight: Math.max(320, Screen.desktopAvailableHeight * 0.85)

    title: "HX ArchGuard"
    width: cardWidth + 2 * pad
    height: Math.max(1, Math.min(stack.implicitHeight + 2 * pad, maxHeight))
    // screenshots get a backdrop; on the desktop only the cards draw
    color: app.screenshotMode ? Theme.background : "transparent"
    visible: forceVisible || cards.visibleCount > 0

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: win.pad
        contentWidth: width
        contentHeight: stack.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: stack.implicitHeight > height
        // new cards arrive at the bottom: keep the newest in view
        onContentHeightChanged: contentY = Math.max(0, contentHeight - height)
        // older cards scrolled out of view at the top: keep the bar showing so the stack reads as scrollable
        QQC.ScrollBar.vertical: ScrollBar {
            policy: flick.clip ? QQC.ScrollBar.AlwaysOn : QQC.ScrollBar.AsNeeded
        }

        ColumnLayout {
            id: stack
            width: flick.width - (flick.clip ? Theme.space3 : 0) // gutter for the scroll bar
            spacing: Theme.space2
            Repeater {
                model: cards
                delegate: CardFrame {}
            }
        }
    }
}
