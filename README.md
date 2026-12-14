# DS Editor Lite

开发文档：[AGENTS.md](./AGENTS.md)

语言分析器/G2p开发文档：[language-manager](https://github.com/wolfgitpr/language-manager)

## 图形渲染后端

在「设置 → 外观 → 窗口」中选择图形渲染后端，重启后生效。默认的「自动」让 Qt Quick 选择后端。下方说明显示当前使用的后端。此设置只影响界面绘制，不影响歌声合成。

命令行参数和 Qt 环境变量优先于保存的偏好。存在覆盖时，下拉框会锁定，原有偏好保持不变。

- 使用 `--graphics-backend` 时，下拉框显示指定的值。显式指定 `auto` 也会锁定，并沿用 Qt 环境变量。命令行参数仅对本次启动及应用内重启生效。
- 未指定命令行参数时，若 `QT_QUICK_BACKEND`、`QMLSCENE_DEVICE` 或 `QSG_RHI_BACKEND` 中任一项非空，下拉框显示 Qt 实际使用的后端。

退出编辑器并移除上述覆盖后，重新启动即可修改偏好。若保存的后端导致界面无法显示，可用 `DsEditorLite --graphics-backend software` 临时启动，在「设置 → 开发者选项 → 应用数据 → 配置文件」中打开目录。退出编辑器后，将 `appConfig.json` 的 `appearance.graphicsBackend` 改为 `"auto"`，再正常启动。

可用的硬件后端取决于操作系统、Qt 构建和驱动。

| 平台 | `--graphics-backend` 参数值 |
| --- | --- |
| Windows | `auto`、`d3d11`、`d3d12`、`opengl`、`vulkan`、`software` |
| macOS | `auto`、`metal`、`opengl`、`software` |
| Linux | `auto`、`opengl`、`vulkan`、`software` |
