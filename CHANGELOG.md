# 更新日志 / Changelog

会话代理 `agent/` 的版本写在 `agent/CMakeLists.txt` 的 `project(VERSION)`; 推 `agent-v<版本>` 标签由 `agent.yml` (Arch 容器) 编译并发 Release (二进制, `BUILT-AGAINST`, `SHA256SUMS`), 安装见 docs/agent.md.

## [agent 0.4.0] - 2027-01-02

### 界面

- 界面换到 HX-UI-Qt 现代 UI (0.25.0): 管理窗口侧栏, 页面切换, 明暗主题, 审批卡片 (#21)
- HX-UI-Qt 升到 v0.26.0; 高风险的「允许」/「授权」按钮用红色调底重新醒目 (#23)

### 发版

- `agent-v*` 标签发 Release, 附 CI 编译的 agent 二进制, 机主不必本机编译
