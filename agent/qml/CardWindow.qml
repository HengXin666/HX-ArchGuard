// The side card stack: sized to its cards, newest at the bottom next to the screen corner
import QtQuick
import QtQuick.Layouts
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

        ColumnLayout {
            id: stack
            width: flick.width
            spacing: Theme.space2
            Repeater {
                model: cards
                delegate: CardFrame {}
            }
        }
    }
}
