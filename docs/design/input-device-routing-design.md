# 输入按设备种类处理（不使用 Direct Manipulation）

编辑器不注册、不链接 Windows Direct Manipulation。触屏、笔、精确式触摸板默认可用，外观设置里没有触摸相关开关与文案；鼠标和离散滚轮保持原样。编辑器画布内的触摸与笔语义见 `touch-and-pen-input-design.md`，本文记录画布之外的部分：分流总则、精确式触摸板与设置兼容。

## 为什么不能保留 Direct Manipulation

`IDirectManipulationManager::Activate(hwnd)` 按**整扇窗口**接管输入。`Touchpad | Wheel` 的设备掩码只决定 QWDMH 把哪些 `WM_POINTERUPDATE` 送进 `SetContact`，挡不住触屏触点被系统交出去——交出去之后没有任何视口认领，指针帧停在按下位置，双指因此卡死。因此以下做法都被否决：

- 把 `registerWindow` 的设备掩码再收成 `Touchpad | Wheel` 后注册回去；
- 保留 `enableDirectManipulation`，只把默认改成 false（启动路径曾无条件调用 `registerDirectManipulation()`，配置值挡不住 `Activate`）；
- 在编辑器 HWND 上再调用 `Activate`。

## 输入去向

```mermaid
flowchart LR
  subgraph devices [设备]
    Mouse
    TouchScreen
    TouchPad
    Pen
  end
  Mouse --> mousePath[既有鼠标和离散滚轮动画]
  TouchScreen --> touchPath[EditorTouchController]
  Pen --> penPath[EditorPenController]
  TouchPad --> padSource[EditorTouchpadPointerSource]
  padSource --> padPath[EditorWheelController]
```

- `Mouse`：不吞。离散滚轮在动画开时做动画，关时即时跳变。
- `TouchScreen`：`QTouchEvent` 交给 `EditorTouchController`。平台把主触点提升成的鼠标是重复流，按设备类型吞掉——不看 `source()`，它在 Windows 上是粘滞的（触点之前若有鼠标或触摸板的 `WM_POINTER`，被提升的触摸鼠标会以 `MouseEventNotSynthesized` 进来）。
- `Stylus`、`Airbrush`、`Puck`：仍走 `EditorPenController` 的 tablet 路径。笔尖、侧键、反端的现有语义不变。
- `TouchPad`：单指移动由系统交给鼠标路径，负责点击和按下拖动。双指平移与捏合由 `EditorTouchpadPointerSource` 取原始触点后交给 `EditorWheelController`。触摸板的触点不执行触摸屏编辑动作，`EditorPointer::isTouchDevice()` 只认 `TouchScreen`。

macOS 的 Qt Cocoa 后端会发送设备类型为 `TouchPad` 的 `QTouchEvent`。`EditorTouchController` 和通用控件的 `TouchClaimFilter` 在处理触点前只接纳 `TouchScreen`，避免把触摸板上的接触、移动重复转换成点击、拖动或触摸屏缩放。这个检查也覆盖 `TouchCancel`，触摸板结束手势不能取消正在进行的触摸屏编辑。

编辑器的 `EditorWheelController` 是触摸板平移与捏合的落点。它复用一份 `EditorTouchGesture` 状态机观察双指变化，只读取 `zoomAxes()` 的主导轴判定，忽略状态机产生的单指、平移和缩放动作。点击、滚动与缩放各由一条路径拥有，不会重复驱动视口。

## 精确式触摸板

Windows 在窗口未登记为触摸板能力窗口时，把触摸板的两指手势折算成鼠标滚轮消息。这样的 `QWheelEvent` 只有 `angleDelta`，`pixelDelta` 为零，`phase()` 恒为 `NoScrollPhase`，全程不产生 `QNativeGestureEvent`，也不产生 `QTouchEvent`。捏合因此退化成离散滚轮档，表现为一格一格的跳变。

编辑器自己接管这条输入。`EditorTouchpadPointerSource` 在视图所属的顶层窗口上调用 `RegisterTouchpadCapableWindow(hwnd, TRUE)`，此后系统把双指手势作为 `WM_POINTER` 消息送到该窗口。每帧用 `GetPointerFrameTouchpadInfo` 取各触点位置，其中 `ptHimetricLocation` 是设备表面的逐指坐标，单位为 0.01 mm，两个触点的位置互不相同且逐帧变化。`rcContact` 与 `pressure` 由系统留空，不使用。

`EditorTouchpadMotion` 把一帧换算成两个量。质心位移乘固定系数换成逻辑像素用于平移，两指间距在相邻帧的比值用于缩放，比值无量纲，不需要知道触摸板尺寸，间距过小的帧按噪声丢弃。测量结果以视图已经认识的两种事件投递：平移是带 `pixelDelta` 与滚动相位的 `QWheelEvent`，缩放由 `Begin`、`Zoom`、`End` 三段 `QNativeGestureEvent` 组成。

处理逻辑收口在 `EditorWheelController`，Legacy 与两个 RHI 后端的 `event()` 调用同一份实现，不要在各视图复制。只有落在已登记视图上的双指帧会被消费，光标在别处时消息原样放行，系统仍按滚轮处理，侧栏与列表因此保持自己的滚动手感。只有单触点的帧一律放行，那是光标移动而不是手势。

平移：

- `pixelDelta` 即时改视口，并按最近一段时间的位移记下速度；
- `ScrollEnd` 用与双指平移同一套衰减做松手滑行（间隔 16 ms、衰减 3.6/秒、低于 20 px/s 停止），不另起一套手感；
- 新的滚轮、原生手势或鼠标按下停掉滑行；
- `ScrollMomentum` 相位是系统自己在滑：只应用这些增量，不再启动编辑器的滑行，避免两段惯性叠加。

捏合：

- 处理 `BeginNativeGesture`、`ZoomNativeGesture`、`EndNativeGesture`，倍率采用系统提供的缩放量，锚点是事件位置映射到控件后的 x 和 y。
- 有原始触点时，直接采用 `EditorTouchGesture` 的累计对数缩放量、阈值与主导轴比例，选择 X、Y 或 XY。判定前暂存原生缩放量，判定后一次应用，手势内保持选定的轴。只有原生手势、没有原始触点的平台保留原有双轴缩放。
- `EndNativeGesture` 按最近的缩放速度做一段短惯性，沿用同一次手势的轴选择。原始触点先抬起或原生手势先结束，都不会把单轴惯性变成双轴。
- `BeginNativeGesture` 停掉进行中的平移惯性与缩放惯性。触摸取消、窗口隐藏和失焦清除触点与尚未应用的缩放量，下一次手势重新判轴。

像素增量不是离散事件，不进离散滚轮的动画档。

## 设置与配置兼容

- 外观页没有 Touch 卡片：没有开关，没有提示文案。
- 旧配置键 `appearance.enableTouchGestures` 与 `appearance.enableDirectManipulation` 不再读写；旧文件里的键被忽略，下次保存时消失。不要把缺键解释成关闭。
- `EditorTouchController` 没有开关，控件始终接受 `QTouchEvent`。
- `EditorSystemGestureSuppressor` 在已登记的编辑区窗口上始终应答 `WM_TABLET_QUERYSYSTEMGESTURESTATUS`，不读外观选项。
- 鼠标滚轮的平滑与否仍由外观里的动画开关决定。

## 回归要点

- 全仓库不出现 `WITH_DIRECT_MANIPULATION`、`QWDMH`、`registerDirectManipulation`、`enableDirectManipulation`、`enableTouchGestures`。
- 鼠标滚轮仍受动画开关控制；精确式触摸板的像素平移不走这档动画。
- 钢琴卷帘、参数编辑器、轨道编排区的捏合都走 `EditorWheelController`，锚点含 x 和 y。有原始触点时按主导轴缩放，两个渲染后端行为一致。
- 触摸板双指帧被消费后，同一次手势不再产生滚轮事件。单指移动仍走鼠标，落点与按下拖动不受影响。
- 光标不在已登记视图上时，双指手势保持系统滚轮行为。
- 触摸板原始触点独自到达时不能点击、拖动或移动视口。回归覆盖 X/Y/XY、触点与原生手势到达顺序、松手惯性、取消和下一次手势重新判轴。
- `ScrollEnd` 有编辑器惯性，`ScrollMomentum` 不叠加，新输入能停掉滑行。
- 吞合成鼠标看设备类型，不看 `source()`；自己的 `sendSyntheticMouse` 不会被吞掉。
- `isTouchDevice` 不含 `TouchPad`。
- 触控板用户回归确认平滑滚动、捏合与松手惯性正常。
- `package-dml-portable` 的 `DsEditorLite` 能配置并链接通过；TouchProbe 不提供 Direct Manipulation 开关，但提供触摸板能力窗口开关。
