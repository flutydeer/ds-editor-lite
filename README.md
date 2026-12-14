# DS Editor Lite

开发文档：[AGENTS.md](./AGENTS.md)

语言分析器/G2p开发文档：[language-manager](https://github.com/wolfgitpr/language-manager)

## 图形渲染后端

在「设置 → 外观 → 窗口」中选择图形渲染后端，重启后生效。默认的「自动」让 Qt Quick 选择后端。下拉框显示保存的偏好，下方说明显示当前使用的后端。此设置只影响界面绘制，不影响歌声合成。

若更改后无法正常显示界面，请先退出编辑器，用 `DsEditorLite --graphics-backend software` 启动，再把偏好改回「自动」。也可以用 `--graphics-backend=auto` 临时忽略已保存的偏好。

显式指定后端只影响此次启动及应用内重启。自动模式沿用 Qt 环境变量，未指定命令行参数时，`QT_QUICK_BACKEND`、`QMLSCENE_DEVICE` 或 `QSG_RHI_BACKEND` 优先于保存的偏好。可用的硬件后端取决于操作系统、Qt 构建和驱动。

| 平台 | `--graphics-backend` 参数值 |
| --- | --- |
| Windows | `auto`、`d3d11`、`d3d12`、`opengl`、`vulkan`、`software` |
| macOS | `auto`、`metal`、`opengl`、`software` |
| Linux | `auto`、`opengl`、`vulkan`、`software` |
