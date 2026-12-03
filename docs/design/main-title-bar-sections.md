# 主标题栏的分段布局契约

主标题栏 `MainTitleBar` 的内容按固定顺序排列：应用图标位、主菜单、项目名下拉、文档操作、弹性空间、播放控制、系统按钮。分隔线只出现在前导簇内相邻的两段之间，即菜单与项目名之间、项目名与文档操作之间。播放控制和系统按钮不参与前导簇，不带分隔线。

## 布局计划

主窗口和分离面板窗口共用 `TitleBarSections`（`src/app/UI/Views/MainTitleBar/TitleBarSections.h`）。字段描述标题栏中的各段。

| 字段 | 含义 |
| --- | --- |
| `appIconInset` | 无边框窗口在左端留出应用图标/拖拽位 |
| `mainMenu` | 菜单栏画在本窗口内 |
| `trafficLightArea` | macOS 无边框窗口的原生红绿灯槽位 |
| `projectSelector` | 项目名下拉 |
| `windowCaption` | 分离窗自绘标题栏中的工程名和面板名称 |
| `documentActions` | 保存等文档操作按钮 |
| `playback` | 播放控制 |
| `systemButtons` | 自绘的最小化/最大化/关闭 |
| `leftMargin` | 左内边距 |

`forMainWindow(useNativeFrame, platform)` 计算主窗口的边框布局，测试可以在任意平台传入目标平台。分离面板通过 `forDetachedPanel(useNativeFrame)` 选择缩减后的布局。

## 构建规则

`WindowTitleLayout.qml` 为各段分配矩形。在项目名、分离窗标题或文档操作之前已经有可见前导段时，才给分隔线分配宽度。Quick 控件可以直接放进这些区域。嵌入式窗口按同一组矩形定位现有控件和系统命中区。

平台持有菜单栏时，菜单控件保留主窗口父对象，原生菜单栏继续关联主窗口的 `windowHandle()`。

## 运行时切换

`setInWindowMenu()` 同步菜单的位置。切换到系统菜单时，窗口内的菜单区域和相邻分隔线一起收起。切回时，同一组操作重新出现在标题栏中。

主窗口通过 `MainWindow::mainMenuInWindow()` 判断菜单是否放在窗口内。

```cpp
!m_mainMenu->isNativeMenuBar() && !appOptions->developer()->hideMainMenuInWindow
```

`isNativeMenuBar()` 覆盖所有由平台持有菜单栏的环境，包括 macOS 与使用 dbusmenu 的 Ubuntu Unity。开发者选项 `hideMainMenuInWindow` 把同一份计划扩展到 Windows/Linux，用于在没有 macOS 机器时预览那套外观。

## macOS 无边框：红绿灯进标题栏

macOS 开无边框时曾出现两个症状：红绿灯另起一行占掉整条原生标题栏，右侧却画着 Windows 风格的三个按钮。

红绿灯那一行来自 QWindowKit 的一次性动作。`NSWindowProxy::setSystemTitleBarVisible(false)` 负责把窗口切成 full-size content（`NSWindowStyleMaskFullSizeContentView`、透明标题栏、隐藏标题），而它只在 `CocoaWindowContext::winIdChanged()` 和 NSView 的 `window` 属性 KVO 回调里各跑一次，函数开头 `[nsview window]` 为空就直接返回。错过这一次，窗口就永远停在原生标题栏状态。

Windows 三键则是判断写成了“是否无边框”：`systemButtons` 只看 `useNativeFrame`，macOS 无边框也满足条件，于是自绘了三键。QWindowKit 官方示例明确用 `#ifndef Q_OS_MAC` 把自绘系统按钮排除掉，macOS 只调 `setSystemButtonArea*`。

现在的规则：

- 计划里 `trafficLightArea` 与 `systemButtons` 互斥。macOS 无边框只置 `trafficLightArea`，`leftMargin` 随之取 0，让红绿灯贴住窗口左边。
- 标题栏左端放一个 74 像素宽、不绘制、不参与 hit-test 的空 widget。它只提供几何，交给 `WidgetWindowAgent::setSystemButtonArea()`，QWK 会把三个标准按钮居中到该矩形内，并在窗口缩放、退出全屏动画后自行重算。不参与 hit-test 意味着这块区域仍然可以拖动窗口。
- `setSystemButtonArea()` 必须在 `setTitleBar()` 之后调用，后者在 macOS 上会把区域清空。
- 窗口 `Show` 时再调一次 `WindowFrameUtils::mergeTitleBarIntoContent()`，幂等地把 full-size content 补上。QWK 那一次能生效时这等于空操作。

对话框走同一套：`DialogTitleBar` 的 `trafficLightArea` 参数打开时只留红绿灯槽位，不再创建自绘关闭按钮。

独立面板使用 `MainTitleBar` 的缩减布局。自绘标题栏在主窗口项目名的位置显示所属工程和当前面板的名称，文字左对齐、垂直居中，宽度不足时在右侧显示省略号。使用窗口内菜单时，标题紧接菜单后的分隔线。使用全局菜单时，标题紧接左侧的系统按钮或图标预留区。使用系统边框时，窗口标题由系统排版。

分离窗口是没有 QWidget parent 的独立顶层窗口，由主窗口显式持有，窗口模型见 `detached-panel-window.md`。macOS 无边框分离窗口也使用同一套 74 像素红绿灯槽位、QWK 定位和 full-size content 补偿，并关闭 Qt 的安全区自动留白。原生红色关闭按钮经 `closeEvent()` 请求重新嵌回主窗口，保留编辑状态。

## 双击标题栏

系统边框模式下没有 window agent，平台自己的标题栏是这一行之上的另一条窄带，双击这一行的空白处原本什么都不发生，与 macOS 上"整个标题栏都能铺满/还原"的预期不符。

`MainTitleBar` 现在自己上报这个手势：`mouseDoubleClickEvent()` 只在落点没有子控件时发 `doubleClicked()`，因为忽略鼠标事件的子控件会把按下事件冒泡上来。`MainWindow` 只在系统边框模式下连接它（无边框时 QWK 自己的 `MouseButtonDblClick` 分支已经在 `isInTitleBarDraggableArea()` 里处理，两处都连会导致来回切换两次），行为是最大化与还原互切，全屏时忽略。

## 宽度预算与压缩顺序

布局先为系统按钮、播放控制、文档操作、分隔线和边距留出空间。Quick 区域使用内容的首选宽度和最小宽度。嵌入式控件通过 `QWidgetItem` 提供尺寸约束，这会把每个自绘系统按钮的 48 × 40 逻辑像素纳入预算。

项目名的首选宽度随工程名变化，范围为 80 到 360 逻辑像素。缩窄窗口时先压缩项目名。项目名达到最小宽度后，主菜单才收起末尾菜单。整个计算使用全部顶级菜单的内联宽度，调整一像素时也按同一次布局结果放置各段。菜单的折叠规则见 `adaptive-main-menu-bar.md`。

项目名的文字区域扣除左内边距和箭头占位，过长时在右端显示省略号。`visibleTitle()` 返回当前显示的文字，悬停提示显示完整工程名。

## 与自适应溢出的关系

`MainTitleBar::setInWindowMenu()` 将菜单位置同步给 `MainMenuView`。在原生菜单栏上，`removeAction()` 会通过 `QMenuBar::actionEvent` 调用 `QPlatformMenuBar::removeMenu()`，从系统菜单栏里摘掉菜单。该状态下的划分恒为“全部内联”，`sizeHint()` 使用 `QMenuBar` 自身的提示。详见 `adaptive-main-menu-bar.md`。

## 回归入口

`TestApplicationGui` 的 `tst_title_bar_layout.cpp` 覆盖以下内容。

- `forMainWindow()` 在 Windows 和 macOS 上的无边框及原生边框布局和间距。
- 分离窗口在各平台、两种边框模式下复用主窗口的系统按钮计划，macOS 无边框没有顶部空白和自绘三键，播放工具靠右。重复分离与关闭重新嵌回后，编辑上下文保持不变。
- 有菜单段时两条分隔线，且首段是菜单控件。
- 摘掉菜单段后只剩一条分隔线，首段是项目名下拉，下拉左侧没有任何分隔线。
- 切回原计划后分段与分隔线数量完全复现。
- 菜单栏离开窗口后划分保持全部内联，`overflowedMenuActions()` 为空。
- 双击标题栏空白处最大化，再次双击还原。子控件接收自己区域中的双击。
- 项目名下拉的首选宽度跟随标题并在 360 处封顶，可被压缩到 80，超长标题绘制省略号且 tooltip 保留全名。
- 菜单栏仍能完整容纳时，项目名承担全部压缩。两种边框模式下，项目名都先达到最小宽度。
- 逐像素缩窄窗口时，菜单保持完整，直到项目名到达最小宽度。独立 Quick 窗口中的各段使用相同的压缩顺序并接收各自的输入。
