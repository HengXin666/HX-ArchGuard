// The window materials the manage window offers: HX-UI-Qt theme presets by their look, flat (HX, Codex chrome),
// frosted glass and liquid glass. Light / dark stays app.themeMode; Theme.engine keeps the chosen preset
// (persistent outside screenshots, in the agent's own QSettings). The approval cards are unaffected: they keep the
// elevated opaque surface so a request always reads the same over any wallpaper.
pragma Singleton
import QtQuick
import HxUi

QtObject {
    readonly property var presets: ["HX", "Frosted", "Liquid Glass"].filter(n => Theme.engine.presets.indexOf(n) >= 0)
    readonly property int current: Math.max(0, presets.indexOf(Theme.engine.presetName))
    function label(name) { return name === "Frosted" ? "磨砂玻璃" : name === "Liquid Glass" ? "液态玻璃" : "平面" }
    function apply(name) { if (Theme.engine.presetName !== name) Theme.engine.applyPreset(name) }
}
