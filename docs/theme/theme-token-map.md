# 主题语义色映射

下表说明各组颜色的使用场景。完整的公开名称以 `src/app/Resources/theme/` 下内置主题变体的 `colors.json` 为准。修改语义色时需同步维护所有内置变体，例如 `lite/dark`、`lite/light`、`neutral/dark` 和 `neutral/light`。CMake 配置时会比较各内置变体的 `tokens` 键集，报告缺少或多出的键。主题加载器也会拒绝缺少任一公开 token 的变体。各主题的内部调色板可以不同。

`cmake/ThemeTokens.cmake` 从键名生成 C++ 枚举和 QML 属性。例如，`editor.splitLine` 在 C++ 中对应 `ThemeToken::EditorSplitLine`，在 QML 中对应 `Theme.editorSplitLine`。画布在应用主题时更新绘制状态，使已有快照和缓存随之刷新。

歌词词格使用[单独的复合样式](theme-qproperty-checklist.md)。外部主题的目录、加载和重载方式见[主题开发工作流](theme-development.md)。

## 命名与分层

`colors.json` 包含内部调色板和公开语义色两部分。

```json
{
    "palette": {
        "neutral.800": "#1D1F26",
        "accent.500": "oklch(78% 0.105 260)"
    },
    "tokens": {
        "surface.sunken": "{neutral.800}",
        "control.border.focus": "{accent.500}"
    }
}
```

- `palette` 为主题内部色阶，只允许颜色字面量。
- `tokens` 为稳定接口，允许颜色字面量或精确别名 `{name}`。
- 样式表通过 `${surface.sunken}` 引用语义色。调色板中的 `neutral.800` 供主题内部使用。
- 深浅主题分别显式给出令牌值，不支持颜色计算表达式。

## 通用 UI Token

### Surface

| Token | 职责 |
|---|---|
| `surface.window` | 应用主窗口和最高层背景 |
| `surface.panel` | 卡片、侧栏、工具面板等一级容器 |
| `surface.raised` | 工具条分组、凸起控件、选项块 |
| `surface.sunken` | 表格、列表、时间轴等下沉区域 |
| `surface.input` | 获得焦点的单行输入框，以及常驻多行编辑区背景 |
| `surface.popup` | 菜单、ComboBox 下拉列表等可交互的不透明浮层 |

Toast、ToolTip 不使用 `surface.popup`，见后文组件 token。

### Text 与 Icon

| Token | 职责 |
|---|---|
| `text.primary` | 绝大多数内容和控件文本 |
| `text.secondary` | 说明、提示、占位文字 |
| `text.emphasis` | 透明控件悬停等需要更高对比度的文本 |
| `text.onAccent` | 实色强调背景上的文本 |
| `text.accent` | 强调色文字（当前工程标题、选中项、拍速稳定态等） |
| `icon.primary` | 默认图标 |
| `icon.secondary` | 次级图标 |
| `icon.disabled` | 禁用图标 |
| `icon.onAccent` | 实色强调背景上的图标 |

禁用文本属于控件状态，使用 `control.foreground.disabled`，不再设置 `text.disabled`。

### Global Border

| Token | 职责 |
|---|---|
| `border.subtle` | 分割线、低对比边界 |
| `border.default` | 非交互容器的普通边界 |
| `border.strong` | 面板轮廓、需要明显分组的边界 |
| `border.focus` | 非标准控件或编辑区域的焦点边界 |

标准控件边框使用下面的 `control.border.*`。全局 `border.*` 不承担控件状态。

### Control State Matrix

通用中性控件从填充、描边、前景三个视觉维度描述。状态词含义如下：

| 状态 | 含义 |
|---|---|
| `default` | 未交互、未选中 |
| `hover` | 未选中且指针悬停 |
| `pressed` | 未选中且按下 |
| `disabled` | 未选中且禁用 |
| `checked` | 选中/开启 |
| `checkedHover` | 选中且悬停；当前只在填充中需要独立值 |
| `checkedPressed` | 选中且按下；当前填充和前景需要独立值 |
| `checkedDisabled` | 选中且禁用；当前填充和前景需要独立值 |

第一版 token 为：

- `control.fill.default / hover / pressed / disabled / checked / checkedHover / checkedPressed /
  checkedDisabled`；
- `control.border.default / hover / pressed / focus / disabled / checked`；
- `control.foreground.default / pressed / disabled / checked / checkedPressed / checkedDisabled`。

没有独立 token 的状态直接复用最接近的已有状态。例如 hover 前景复用 `default`，
checkedHover 前景复用 `checked`。只有设计或现有样式要求不同颜色时才增加新 token。

特殊控件可以直接使用矩阵的一部分，也可以在组件层覆盖。例如 TagButton 可覆盖 checked 描边，
Mute/Solo 可覆盖 checked 色相；未覆盖的状态继续使用通用矩阵。

### Accent、Selection、Status 与 Layer

| Token | 职责 |
|---|---|
| `accent.default` | 主题主强调色 |
| `accent.hover` | 实色强调元素悬停 |
| `accent.pressed` | 实色强调元素按下 |
| `accent.muted` | 中等透明/低强调版本 |
| `accent.subtle` | 选择提示等极弱强调版本 |
| `selection.fill` | 通用选择区域填充 |
| `selection.hoverFill` | 已选择区域悬停时的填充 |
| `selection.border` | 通用选择区域边框 |
| `selection.text` | 原生文本选择前景 |
| `selection.textFill` | 原生文本选择的实色背景 |
| `selection.inactiveFill` | 非活动窗口或非焦点选择填充 |
| `list.selection.fill` | 列表、侧栏、下拉选项等列表项的选中填充 |
| `list.selection.hoverFill` | 列表项已选中时的悬停填充 |
| `list.selection.foreground` | 列表项选中时的文本和图标颜色 |
| `list.hoverFill` | 列表项未选中时的悬停或默认轻量填充 |
| `status.info` | 信息/处理中反馈 |
| `status.success` | 成功反馈 |
| `status.warning` | 警告反馈 |
| `status.warning.surface` | 警告横幅背景 |
| `status.warning.border` | 警告横幅描边 |
| `status.error` | 错误、危险操作反馈 |
| `shadow.popup` | 浮层、Toast、ToolTip 阴影 |
| `overlay.scrim` | 模态遮罩、范围外压暗层 |

`accent.*` 描述强调色阶，不替代控件状态。需要独立调色的控件应使用自己的 token，例如列表项使用 `list.*`，复选框、滑杆等仍可把 checked 状态连接到 accent。

### Toast 与 ToolTip

| Token | 职责 |
|---|---|
| `toast.background` | Toast 的轻量半透明背景 |
| `toast.border` | Toast 的半透明描边 |
| `toast.text` | Toast 消息文本，可引用 `text.emphasis` |
| `tooltip.background` | ToolTip 背景 |
| `tooltip.border` | ToolTip 描边 |
| `tooltip.text` | ToolTip 辅助说明文本；标题仍可使用 `text.emphasis` |

### 通用组件补充

| Token | 职责 |
|---|---|
| `toolButton.fill.checked` | 工具按钮中性 checked 填充，不表达主题强调 |
| `toolButton.fill.checkedHover` | 中性 checked 工具按钮的悬停填充 |
| `toolButton.fill.pressed` | 工具按钮按下填充 |
| `toolButton.border.checked` | 中性 checked 工具按钮的描边 |
| `checkBox.fill.unchecked` | 未选中复选框的默认填充 |
| `checkBox.fill.uncheckedHover` | 未选中复选框的悬停填充 |
| `checkBox.fill.uncheckedPressed` | 未选中复选框的按下填充 |
| `button.primary.fill` | 主要按钮默认填充 |
| `button.primary.fillHover` | 主要按钮悬停填充 |
| `button.primary.fillPressed` | 主要按钮按下填充 |
| `button.primary.fillDisabled` | 主要按钮禁用填充 |
| `button.primary.foreground` | 主要按钮默认前景 |
| `button.primary.foregroundPressed` | 主要按钮按下前景 |
| `button.primary.foregroundDisabled` | 主要按钮禁用前景 |
| `switch.trackOff` | 开关未选中轨道 |
| `switch.trackOn` | 开关选中轨道 |
| `switch.thumbOff` | 开关未选中滑块 |
| `switch.thumbOn` | 开关选中滑块 |
| `switch.trackOff.disabled` | 开关禁用时的未选中轨道 |
| `switch.trackOn.disabled` | 开关禁用时的选中轨道 |
| `switch.thumbOff.disabled` | 开关禁用时的未选中滑块 |
| `switch.thumbOn.disabled` | 开关禁用时的选中滑块 |
| `scrollbar.handle` | 滚动条手柄默认填充 |
| `scrollbar.handleHover` | 滚动条手柄悬停填充 |
| `scrollbar.handlePressed` | 滚动条手柄按下填充 |
| `scrollbar.handleEmphasis` | 需要高对比度的滚动条手柄填充 |
| `slider.track.inactive` | 滑杆未激活轨道 |
| `slider.track.inactiveSubtle` | 低对比度滑杆未激活轨道 |
| `slider.track.active` | 滑杆已激活轨道 |
| `slider.thumb.fill` | 滑杆手柄填充 |
| `slider.thumb.border` | 滑杆手柄描边 |
| `slider.thumb.borderStrong` | 高对比度滑杆手柄描边 |
| `window.closeButton.hover` | 系统关闭按钮悬停填充 |
| `window.closeButton.pressed` | 系统关闭按钮按下填充 |
| `playback.control.playingFill` | 播放进行状态填充 |
| `playback.control.pausedFill` | 暂停状态填充 |
| `transport.expand.border` | 标题栏读数展开区边线，浅色画整圈，深色只画上沿 |

## 编辑领域 Token

### Editor 与 Piano

| Token | 职责 |
|---|---|
| `editor.canvas` | 轨道、钢琴卷帘和参数编辑器主画布 |
| `editor.canvasAlternate` | 相邻行、黑键行或局部层的交替底色 |
| `editor.clipMuted.fill` | 静音剪辑标题带的实色填充，主体透明层也由它派生 |
| `editor.clipMuted.line` | 静音剪辑边框 |
| `editor.clipMuted.foreground` | 静音剪辑标题文字与前置静音图标 |
| `editor.clipMuted.content` | 静音剪辑的音符与波形 |
| `editor.trackListHeader` | 轨道列表表头背景 |
| `editor.grid.bar` | 小节主网格线 |
| `editor.grid.beat` | 拍网格线 |
| `editor.grid.subdivision` | 细分网格线 |
| `editor.playhead` | 当前播放位置 |
| `editor.lastPlayhead` | 上次/辅助播放位置 |
| `editor.loop` | 启用的循环标记 |
| `editor.loopDisabled` | 禁用的循环标记 |
| `editor.selection.border` | 编辑器框选边框 |
| `editor.selection.fill` | 编辑器框选填充 |
| `editor.clipHandle.fill` | 触摸缩放的轨道剪辑把手环的环带填充 |
| `editor.clipHandle.border` | 轨道剪辑把手环只描在外沿的那道细线 |
| `editor.clipHandle.grip` | 轨道剪辑把手环左右两条竖带正中的握把指示线 |
| `editor.splitLine` | 轨道和钢琴卷帘的分割预览线及端点 |
| `editor.trackHover` | 轨道列表行悬停填充 |
| `editor.transform.boundary` | 参数/音高变换工具边界线（默认态） |
| `editor.transform.boundaryHover` | 变换边界线悬停态 |
| `editor.transform.shoulderFill` | 变换选区两端 shoulder 区填充 |
| `editor.transform.targetFill` | 变换选区中段 target 区填充 |
| `editor.transform.handleFill` | 变换百分比手柄填充 |
| `editor.transform.handleBorder` | 变换百分比手柄描边 |
| `editor.transform.handleText` | 变换手柄百分比文字 |
| `piano.key.white` | 钢琴白键（卷帘左栏竖排键盘与 MIDI 页试听键盘） |
| `piano.key.black` | 钢琴黑键（同上） |
| `piano.key.divider` | 钢琴键分隔线（同上） |
| `piano.roll.blackRow` | 钢琴卷帘黑键行背景 |
| `piano.roll.octaveDivider` | 钢琴卷帘八度分隔线 |
| `piano.roll.noteSelectedBorder` | 选中音符边框 |
| `piano.roll.noteHandle.fill` | 触摸缩放的音符把手环的环带填充（白，深色主题略暗一档） |
| `piano.roll.noteHandle.border` | 把手环只描在外沿的那道细线（浅色背景上把白环从浅色音符与浅色画布上分离） |
| `piano.roll.noteHandle.grip` | 把手环左右两条竖带正中的握把指示线 |
| `piano.roll.pronunciation` | 音符内发音文本 |
| `piano.roll.overlay` | 音符范围覆盖层 |
| `piano.roll.background` | 钢琴卷帘编辑器容器背景（默认透明以透出面板） |

编辑器选择不直接复用通用 `selection.*`：它画在高信息密度画布上，需要独立控制对比度。

### Curve 与 Meter

| Token | 职责 |
|---|---|
| `curve.guide` | 参数刻度、毕业线、关键帧辅助线 |
| `curve.original` | 原始/参考曲线 |
| `curve.edited` | 参数曲线的编辑结果 |
| `pitch.curveEdited` | 钢琴卷帘中编辑后的音高曲线 |
| `curve.anchor` | 普通锚点和锚点曲线 |
| `curve.anchorSelected` | 选中锚点和预览锚点 |
| `meter.dimmed` | 电平表未点亮段 |
| `meter.safe` | 安全电平段 |
| `meter.warning` | 已进入警告阈值、但尚未临界的电平段 |
| `meter.critical` | 临界电平段 |
| `meter.clipped` | 削波指示 |
| `meter.readout` | hover 读数文本与悬停线（非主填充；主填充是 safe/warning/critical 渐变） |
| `meter.readoutBack` | 读数背板 |
| `meter.peakHold` | 峰值保持线 |
| `meter.trackBack` | 轨道控制区电平表背景 |

电平色保留领域命名，不直接等同于 `status.*`。当前 `warnColor` 实际为绿色，其含义是电平
区间，而不是全局警告。

### Timeline Task

| Token | 职责 |
|---|---|
| `timeline.background` | 时间线标尺与任务片段背景 |
| `timeline.task.pending` | 尚未执行的任务片段 |
| `timeline.task.runningLow` | 运行中脉动的低强度端点 |
| `timeline.task.runningHigh` | 运行中脉动的高强度端点 |
| `timeline.task.success` | 成功完成的任务片段 |
| `timeline.task.failed` | 执行失败的任务片段 |

实现动画时使用 `t = (sin(phase) + 1) / 2` 在两个端点间插值，建议采用 OKLab 插值。

### Timeline Ruler

| Token | 职责 |
|---|---|
| `timeline.ruler.barTick` | 小节刻度线 |
| `timeline.ruler.beatScale` | 拍号刻度文本 |
| `timeline.ruler.beatTick` | 拍刻度线 |
| `timeline.ruler.subdivisionFrom` | 细分网格渐变起点 |
| `timeline.ruler.subdivisionTo` | 细分网格渐变终点 |

### Phoneme、Speaker Mix 与 Mixer

| Token | 职责 |
|---|---|
| `phoneme.hint` | 音素视图提示文本 |
| `phoneme.text` | 音素视图正文 |
| `phoneme.positionLine` | 音素位置线 |
| `phoneme.noteBoundary` | 音素视图音符边界 |
| `phoneme.waveform` | 音素视图波形 |
| `speakerMix.position.text` | 说话人位置标签文本 |
| `speakerMix.position.fill` | 说话人位置标签背景 |
| `speakerMix.position.border` | 说话人位置标签边框 |
| `speakerMix.track` | 说话人混合条轨道 |
| `speakerMix.segmentText` | 说话人混合色块上的文本 |
| `speakerMix.divider` | 说话人混合条分隔线 |
| `speakerMix.dividerDragging` | 拖动中的分隔线 |
| `speakerMix.emptyState.fill` | 说话人混合编辑器空状态遮罩 |
| `speakerMix.emptyState.text` | 说话人混合编辑器空状态文本 |
| `speakerMix.plot.fill0`–`fill11` | 参数面板声线混合堆叠面积填充与关键帧外圈点（按调色板索引） |
| `speakerMix.plot.line0`–`line11` | 声线混合面积描边与关键帧内点（按调色板索引，透明度烤入值） |
| `speakerMix.plot.keyframeLine` | 声线混合关键帧竖线 |
| `speakerMix.plot.keyframeLineHover` | 声线混合关键帧竖线（悬停） |
| `speakerMix.plot.bypassedText` | 声线混合 Bypassed 角标文本 |
| `speakerMix.plot.selectedDot` | 声线混合选中关键帧点内芯 |
| `speakerMix.plot.selectionBorder` | 声线混合框选边界线 |
| `speakerMix.plot.selectionFill` | 声线混合框选填充 |
| `mix.fader.trackInactive` | 增益推子未激活轨道 |
| `mix.fader.thumbFill` | 增益推子手柄填充 |
| `mix.fader.thumbBorder` | 增益推子手柄描边（浅色主题中性灰勾边；深色主题透明保持无描边） |
| `mix.pan.centerGraduate` | 声像滑杆中心刻度线 |

### Mute / Solo Button Variant

未选中状态直接使用通用 `control.*`。组件 token 只覆盖带业务色的 checked 状态：

| 前缀 | 后缀 |
|---|---|
| `button.mute` | `checked.foreground`、`checked.fill`、`checkedHover.fill`、`checkedPressed.fill` |
| `button.solo` | `checked.foreground`、`checked.fill`、`checkedHover.fill`、`checkedPressed.fill` |

这套变体供轨道、片段和混音台共享，不绑定到 `mixer` 命名空间。禁用状态先回退到通用
`checkedDisabled`，只有发现 Mute/Solo 需要特殊禁用表现时才增加组件 token。

Mute/Solo 按钮不绘制外框。`control.border.*` 只为需要描边的控件提供颜色。

## 其他样式来源

- `app-color-palette.json` 定义轨道、音符、说话人的业务颜色。根据色块动态计算的前景由使用处决定。
- `DsEditor.Controls` 中的 `UiMetrics` 提供常用控件高度、圆角、间距与字号。画布几何使用编辑器自己的坐标和缩放规则。
- 时间线脉动的中间色由动画在主题提供的两个端点之间插值。
- 电平表的安全、警告和临界区间由阈值决定，`meter.*` 只控制这些区间的颜色。
