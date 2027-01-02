// Root: the card stack window and the management window; context objects app, cards, polkit, guard
import QtQuick
import HxUi

QtObject {
    id: root
    property CardWindow cardWindow: CardWindow {}
    property ManageWindow manageWindow: ManageWindow {}

    // screenshot runner: show one view in one theme
    function prepareShot(shot, theme) {
        app.themeMode = theme
        if (shot === "cards" || shot === "chain") {
            manageWindow.hide()
            cardWindow.forceVisible = true
            cardWindow.expandChains = shot === "chain"
        } else {
            manageWindow.openPage(shot)
        }
    }

    // the window material (Materials: flat / frosted / liquid) survives a restart; screenshots always wear the default
    Component.onCompleted: {
        if (app.screenshotMode)
            Theme.engine.applyPreset("HX")
        else
            Theme.engine.persistent = true
    }

    property Binding themeBinding: Binding { target: Theme; property: "mode"; value: app.themeMode }
    property Binding motionBinding: Binding {
        target: Theme; property: "reducedMotion"; value: true; when: app.reducedMotion
    }
    property Connections appConnections: Connections {
        target: app
        function onManageRequested(page) { root.manageWindow.openPage(page) }
    }
}
