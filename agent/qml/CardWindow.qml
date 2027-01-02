// The side card stack: sized to its cards. HX-UI-Qt's NoticeHost (`notices`) places it in the top-right corner of the
// screen the user works on, below the panel, and shows it while a card is not parked on HX-Island. The oldest card
// keeps the corner and newer ones join below, so nothing moves under the pointer when a card arrives. It mirrors
// HX-UI-Qt's NoticeWindow / NoticeStack (same padding, smooth wheel, newest in view) but draws from CardModel, not from
// the host's ledger: the cards' contents (commands, identities, the password prompt) never go into the ledger the
// island reads
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as QQC
import HxUi

Window {
    id: win
    property bool forceVisible: false
    property bool expandChains: false // the "chain" screenshot: every card shows its process chain open, oldest on top
    readonly property int pad: Theme.space3
    readonly property int cardWidth: 392
    readonly property int maxHeight: Math.max(320, notices.maxHeight > 0 ? notices.maxHeight : Screen.desktopAvailableHeight * 0.85)

    title: "HX ArchGuard"
    width: cardWidth + 2 * pad
    height: Math.max(1, Math.min(stack.implicitHeight + 2 * pad, maxHeight))
    // screenshots get a backdrop; on the desktop only the cards draw
    color: app.screenshotMode ? Theme.background : "transparent"
    visible: forceVisible || notices.windowWanted

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: win.pad
        contentWidth: width
        contentHeight: stack.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        HxSmoothScroll.duration: Theme.durBase // smooth wheel, 1:1 touchpad
        clip: stack.implicitHeight > height
        interactive: clip
        // new cards arrive at the bottom: keep the newest in view
        onContentHeightChanged: contentY = win.expandChains ? 0 : Math.max(0, contentHeight - height)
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
