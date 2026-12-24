// Placeholder for guard pages while hx-archguard-homed is not running
import QtQuick
import QtQuick.Layouts
import HxUi

EmptyState {
    Layout.fillWidth: true
    iconName: "shield"
    title: "主目录守卫未运行"
    text: "polkit 审批照常工作。安装守卫: scripts/homed-install.sh (默认只记录不拦截)"
}
