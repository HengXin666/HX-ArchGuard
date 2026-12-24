// The card stack window: a layer-shell surface in a screen corner on Wayland (no focus theft, no dimming,
// keyboard only when clicked), else a frameless tool window kept in the bottom-right corner
#pragma once

class QQuickWindow;

namespace ag {

// call before the window is first shown; returns true when layer-shell is used
bool setupSideWindow(QQuickWindow *window);

} // namespace ag
