# 窗口内弹层行为对齐清单

本文记录窗口内弹层（`Popup.Item` 与 `OverlayPopup`）和独立 `Qt::Popup` 窗口弹层之间尚未对齐的行为、处理状态和后续验收项。实现契约见 [窗口内弹层设计](../design/in-window-popups.md)。

## 背景

独立 `Qt::Popup` 窗口除了把弹层画在窗口外，还自带输入抓取、窗口激活生命周期和快捷键作用域。换成窗口内 Overlay 后，Qt Quick 只提供弹层导航、子菜单和焦点链，其余行为需要由编辑器自己补齐。同时，一批旧代码仍按 `QWindow::type() == Qt::Popup` 或 `QQuickWindow::activeFocusItem()` 识别弹层，需要逐步迁移。

## P0：输入与关闭

### P0-1 点击弹层外会穿透到底层控件

现象：非模态 `Popup.Item` 的关闭按下会继续派发给命中项，关闭弹层的同时触发下面的按钮或编辑器。再次点击打开它的锚点会“关了又开”。

处理：`PopupWindowStyle` 维护当前窗口内已打开的弹层，并在 Overlay 中放置一个位于弹层下方的透明输入屏障 `PopupShieldItem`。屏障截获落在所有弹层之外的 hover、滚轮、按下和抬起，Qt Quick Overlay 仍按原有 `closePolicy` 关闭弹层，但同一次手势不会再到达窗口内容。嵌套弹层外层内的点击由注册表在关闭顶层弹层时吞掉。右键关闭手势同样被吞掉，随后由 Windows 生成的 `ContextMenu` 事件也不会落到下面的画布。屏障只在弹层登记后的下一次指针事件前按需挂载，避免在 `aboutToShow` 阶段改动 Overlay 子项而影响菜单首次布局。

验收：`inWindowPopupOutsidePressDismissesWithoutActivation`。点击底层按钮只关闭弹层，下一次点击才生效。重复点击锚点只关闭，不会重新打开。

### P0-2 非模态弹层不再是输入屏障

现象：指针在弹层外时底层仍会 hover、刷新光标、滚轮滚动。

处理：`PopupShieldItem` 接受 hover、wheel、touch 和鼠标事件并覆盖整个窗口内容区，显示期间位于弹层之下。弹层关闭后立即从 Overlay 脱离。

验收：`inWindowPopupBlocksUnderlyingPointerAndWheel`。弹层打开时底层 HoverHandler 不触发，WheelHandler 不计数，关闭后两者恢复。

### P0-3 窗口失活、切换窗口或最小化后弹层不关闭

现象：旧 `EditorPopupWindow` 监听焦点窗口变化，Qt 弹层窗口会随 owner 失活或隐藏而关闭。窗口内弹层只有 `CloseOnPressOutside`，同一窗口之外的事件到不了这里。

处理：`PopupWindowStyle` 的弹层注册表监听目标窗口的 `WindowDeactivate`、`Hide` 以及应用的 `ApplicationDeactivate`，关闭该窗口内全部已打开弹层。

验收：`inWindowPopupClosesWhenOwnerDeactivates`。真实 Alt+Tab、点击其他文档窗口和最小化恢复另行实机确认。

## P1：键盘与焦点

### P1-1 主窗口快捷键和菜单助记符在弹层打开时仍然生效

现象：焦点窗口仍是 owner，`Space`、`Alt+L`、`Delete`、`Ctrl+S` 等窗口快捷键会透过菜单或下拉执行。`EditorShortcutUtils` 仍按焦点窗口是否为 `Qt::Popup` 判断是否抑制快捷键。

处理：注册表在窗口内存在打开的已注册弹层时接受 `ShortcutOverride`。`EditorShortcutUtils` 和 `MainMenuView` 的助记符处理显式查询 `PopupWindowStyle::hasOpenPopup()`，与旧窗口抓取下的快捷键作用域一致。弹层内获得焦点的文本输入仍由控件自己处理输入键。

验收：`inWindowPopupBlocksWindowShortcuts`。弹层内按 `Space` 不触发窗口 `QShortcut`，关闭后恢复。

### P1-2 曲速、拍号、时间码表单打开后 Esc 不生效

现象：`OverlayPopup` 的 Escape 只挂在 `formHost` 的 `Keys.onEscapePressed`，`focus: true` 后 active focus 落在 Popup 包装项，表单还没有被点击时 handler 收不到。旧 `TransportPopupWindow::keyPressEvent` 在窗口层无条件处理 Escape。

处理：`OverlayPopup` 的 `formHost` 自身声明 `focus: true`，弹层打开时 active focus 直接落在表单 FocusScope。Escape 仍通过 `escapePressed` 信号走原来的取消编辑和丢弃草稿流程。

验收：`transportPopupsCancelWithEscapeBeforeFieldFocus`。点击打开曲速弹层、右键打开拍号弹层和时间码弹层后，不点击任何字段直接按 Esc 都会关闭。

### P1-3 焦点模型的取舍

旧 `EditorPopupWindow` 使用 `Qt::WindowDoesNotAcceptFocus`，不改变 owner 的 active focus。窗口内弹层必须接管 owner 的 `activeFocusItem` 才能支持键盘导航和文本输入。

决定：窗口内弹层统一采用 `Popup.Item` 取 `activeFocusItem` 的模型。关闭时依赖 Qt Quick 的 `lastActiveFocusItem` 恢复此前焦点，表单在打开时主动把焦点放到自身 FocusScope。原先围绕“窗口不接收焦点”写的恢复代码按 P2 清理，不再作为行为依据。

## P2：旧窗口假设的迁移

- `ToolTip.cpp` 原来只按顶层 `Qt::Popup` 窗口识别弹层，窗口内弹层打开时已有 tooltip 不消失，底层的 hover 定时器也继续工作。现在 `ToolTip::setPopupOpenQuery` 由弹层注册表提供窗口内弹层查询，`ToolTip::present` 在弹层打开时拒绝显示，注册表在弹层登记时调用 `ToolTip::dismissAll` 隐藏已经显示的 C++ tooltip。原生 `Qt::Popup` 判断保留给仍存在的原生弹层。验收：`inWindowPopupDismissesAndBlocksToolTips`。
- `EditorContextMenuPresenter` 原来的 `presented` 只在弹出窗口是 `Qt::Popup` 时绑定上下文和安装 `Leave` 过滤器。窗口内弹层没有窗口级 `Leave`，该分支和 `eventFilter` 已删除，悬停命令清理由菜单自身的 `currentIndex` 变化通知。上下文仍由 presenter 的 `SingletonRegistry::Scope` 维持。
- `ClipEditorToolBarViewPrivate::ownPopup` 与 `restorePopupFocus` 已删除，QML 里的三处调用一并移除。关闭后的焦点恢复统一交给 Qt Quick 的 `lastActiveFocusItem`。
- `ParamEditorToolBarView::bindPopupWindow`、`popupVisibilityChanged` 和 `m_openPopup` 已删除，参数选择器内容项不再挂 `bindPopupWindow`。选择器仍靠 `openSelectorPopup` 把键盘焦点放在字段上。
- `TextContextTarget::popupHasFocus` 已删除，`TextEditContext` 不再保存 `popupWindow`，`ownsFocus()` 只看菜单的可见状态。`restoreEditorFocus(bool)` 去掉了等待隐藏原生弹层焦点事件的排队分支，只保留窗口激活和焦点恢复。
- `PopupFocus::restore` 的隐藏 `Qt::Popup` 保护判断按通用原生弹层兼容保留，并补了说明。窗口内弹层的焦点恢复不再依赖这个分支。

## P3：边界行为与实机验证

- 触摸和触控笔的旧窗口修补没有照搬。注册表已忽略系统提升的合成鼠标事件，和 Qt Quick 自己的去重规则一致。`MainMenuPopupPresenter` 的 `consumeTouchMouse` 保留给主菜单自己的 qGuiApp 指针过滤。旧 `PopupWindowStyle::eventFilter` 中针对空 `TouchCancel`、触摸生成鼠标和触控笔转发的事件修补是否仍必要，以及触摸长按、拖选、笔按下时弹层出现的表现，需要真实触屏和触控笔验证，按约定本轮暂缓。
- 窗口内弹层的统一边距已从 6 改为 8，与 `OverlayPopup` 和 `ThemedMenu` 的定位边距一致。`ThemedMenu` 的 `window - 16` 限制和 `OverlayPopup` 的 `window - 16` 限制保持不变。极小窗口下菜单滚动可达性、工程切换框头部压缩、时间码 320 最小宽度和子菜单翻转遮挡需要真实桌面逐项验收，本轮暂缓。

## 验证记录

- `cmake --preset tests` 的 `TestApplicationGui` 目标构建通过，使用独立目录 `build/Tests`，没有打断正在运行的 `build/Debug` 实例。
- 新增和改动的弹层用例全部通过：`inWindowPopupOutsidePressDismissesWithoutActivation`、`inWindowPopupBlocksUnderlyingPointerAndWheel`、`inWindowPopupBlocksWindowShortcuts`、`inWindowPopupClosesWhenOwnerDeactivates`、`inWindowPopupDismissesAndBlocksToolTips`、`transportPopupsCancelWithEscapeBeforeFieldFocus`，以及受契约变化影响的工程切换框、播放控制、工具条、轨道选择、参数面板和设置路径用例。
- 完整 `TestApplicationGui`：**386 passed，0 failed，1 skipped**（`QT_QPA_PLATFORM=offscreen`，约 294 秒）。该轮包含上面的新增行为用例、主菜单淡入期间切换用例和合并后的主分支测试。

## 追加：主菜单悬停切换在淡入期间丢失

现象：指针在主菜单条上快速左右移动时菜单切换不跟手，指针已经停在“帮助”上，展开的仍是之前的菜单。

原因：`ApplicationMenuPopup` 原来在 `onOpened` 才调用 `presenter.presented()` 登记菜单和安装 qGuiApp 指针过滤器，而菜单有 `enter` 淡入动画，`onOpened` 要等 120ms 的淡入结束才触发。这段时间主菜单悬停切换的过滤器还没有安装，移动到其他菜单按钮的事件不会触发切换，停在那里后菜单也不会再改。

处理：把 `presenter.presented(sourceMenu, contentItem)` 移到 `onAboutToShow`，在 `rebuild()` 之后、淡入开始前登记菜单和安装过滤器。`firstEnabled()` 仍留在 `onOpened`。验收：`mainMenuHoverFollowsPointerAcrossTitleBar` 开启动画后点击一个顶级菜单，立即移动到最后一个菜单按钮，最终展开的必须是最后一个菜单。
