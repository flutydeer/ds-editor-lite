# 输入按设备种类处理（不使用 Direct Manipulation）

编辑器不链接 Windows Direct Manipulation，触摸板的双指识别交给 Interaction Context（`ninput.lib` 的 `NInput.dll`），输入路由始终留在自己手里。触屏、笔、精确式触摸板默认可用，外观设置里没有触摸相关开关与文案。鼠标和离散滚轮保持原样。编辑器画布内的触摸与笔语义见 `touch-and-pen-input-design.md`，本文记录画布之外的部分：分流总则、精确式触摸板与设置兼容。

## 为什么不使用 Direct Manipulation

`IDirectManipulationManager::Activate(hwnd)` 只把窗口登记进 DM 的管线，不直接抢输入，输入归属由逐触点的 `SetContact` 决定。真正的问题是两点。其一，viewport 处于 `RUNNING` 或 `INERTIA` 时 DM 自己做命中测试，命中区域的输入应用再也看不到（`DIRECTMANIPULATION_VIEWPORT_OPTIONS_EXPLICITHITTEST` 关闭时的既定行为）。其二，`SetContact` 之前必须 `DeferContact`，漏掉这一步会让指针帧停在按下位置，双指看起来卡死。

即使按文档配上 `EXPLICITHITTEST` 与 `INPUT` 模式，DM 仍在窗口与应用之间插入一个系统仲裁者和一条 delegate 线程，而它提供的识别能力 Interaction Context 已经全部提供，且 API 里没有窗口这个概念。因此以下做法依旧否决：

- 在编辑器 HWND 上调用 `Activate`；
- 把 `registerWindow` 的设备掩码收成 `Touchpad | Wheel` 后注册回去；
- 保留 `enableDirectManipulation` 一类的开关。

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
  padSource --> padRecognizer[Interaction Context]
  padRecognizer --> padLock[EditorTouchpadGestureLock]
  padLock --> padPath[EditorWheelController]
```

- `Mouse`：不吞。离散滚轮在动画开时做动画，关时即时跳变。
- `TouchScreen`：`QTouchEvent` 交给 `EditorTouchController`。平台把主触点提升成的鼠标是重复流，按设备类型吞掉——不看 `source()`，它在 Windows 上是粘滞的（触点之前若有鼠标或触摸板的 `WM_POINTER`，被提升的触摸鼠标会以 `MouseEventNotSynthesized` 进来）。
- `Stylus`、`Airbrush`、`Puck`：仍走 `EditorPenController` 的 tablet 路径。笔尖、侧键、反端的现有语义不变。
- `TouchPad`：单指移动由系统交给鼠标路径，负责点击和按下拖动。双指平移与捏合由 `EditorTouchpadPointerSource` 取原始触点，先交给 Interaction Context，识别器不认这块板时改由 `EditorTouchpadMotion` 计算，再送进 `EditorWheelController`。触摸板的触点不执行触摸屏编辑动作，`EditorPointer::isTouchDevice()` 只认 `TouchScreen`。

macOS 的 Qt Cocoa 后端会发送设备类型为 `TouchPad` 的 `QTouchEvent`。`EditorTouchController` 和通用控件的 `TouchClaimFilter` 在处理触点前只接纳 `TouchScreen`，避免把触摸板上的接触、移动重复转换成点击、拖动或触摸屏缩放。这个检查也覆盖 `TouchCancel`，触摸板结束手势不能取消正在进行的触摸屏编辑。

编辑器的 `EditorWheelController` 是触摸板平移与捏合的落点。它复用一份 `EditorTouchGesture` 状态机观察双指变化，只读取 `zoomAxes()` 的主导轴判定，忽略状态机产生的单指、平移和缩放动作。点击、滚动与缩放各由一条路径拥有，不会重复驱动视口。

## 精确式触摸板

Windows 在窗口未登记为触摸板能力窗口时，把触摸板的两指手势折算成鼠标滚轮消息。这样的 `QWheelEvent` 只有 `angleDelta`，`pixelDelta` 为零，`phase()` 恒为 `NoScrollPhase`，全程不产生 `QNativeGestureEvent`，也不产生 `QTouchEvent`。捏合因此退化成离散滚轮档，表现为一格一格的跳变。

编辑器自己接管这条输入。`EditorTouchpadPointerSource` 在视图所属的顶层窗口上调用 `RegisterTouchpadCapableWindow(hwnd, TRUE)`，此后系统把双指手势作为 `WM_POINTER` 消息送到该窗口。每帧用 `GetPointerFrameTouchpadInfo` 取各触点位置，其中 `ptHimetricLocation` 是设备表面的逐指坐标，单位为 0.01 mm，两个触点的位置互不相同且逐帧变化。`rcContact` 与 `pressure` 由系统留空，不使用。

一帧会按每个触点各发一条 `WM_POINTER` 消息，每条都带着整帧。触点抬手的那一帧里，已经离开的触点仍留在记录中，只是 `POINTER_FLAG_UP` 置位，所以两个触点同帧抬起时这一帧依然是两条记录。手势按「还在按下的触点」判断，剩下不足两个就是手势结束的那一帧：`ScrollEnd` 在这一帧发出，松手滑行由此启动，下一笔手势也不会继承上一笔。按记录数判断会让这一帧看起来是又一轮平移，滑行永远起不来。

触点先交给 Interaction Context，这是系统的手势识别器。它回报**一个**操纵的累计变换，平移与缩放同时给出，系统不做二者取一，取一的判定在 `EditorTouchpadGestureLock`：缩放一旦成立，这次手势就锁成缩放，其后平台附带报出的平移全部丢弃，直到触点离开。这与浏览器的行为一致——Edge 与 Chrome 在触摸板上同样把一次手势锁成滚动或缩放，并且缩放是终态，缩放期间不再平移，否则内容会在手指下滑动，缩放焦点跟着漂移。平移起步前还有一段初始死区，用来压住触点噪声。死区量的是从手势起点累计走的距离，而不是单帧的增量：慢速平移每一帧的增量都可能低于死区，累计位移跨过之后才开始滚动，被压住的位移随首帧一起发出，不会丢。

识别器的配置为 `MANIPULATION`、`TRANSLATION_X`、`TRANSLATION_Y`、`SCALING`、`RAILS_X`、`RAILS_Y`，单位为 himetric。`RAILS` 提供轴向导轨，斜向拖动会被系统收成单轴。**不配置 `SCALING_INERTIA`**：缩放随手指停下。**也不配置 `TRANSLATION_INERTIA`**，松手滑行继续由 `EditorWheelController` 负责，两段惯性叠加会让滑行距离翻倍。

**识别器并不总是认得出这块触摸板。** 虚拟触摸板的触点不带接触面积（`rcContact` 为空），实测识别器对它一次回报都没有。因此每笔手势都会检查：触点明显移动而连续 6 帧（约 0.1 秒）没有任何回报，就当这块板子识别器不认，**同一笔立刻**转由 `EditorTouchpadMotion` 处理，并在整个会话内记住这个结论，后续笔画不再重复尝试。识别器创建失败（`CreateInteractionContext` 返回错误）同样落到这条路上。

`EditorTouchpadMotion` 是默认路径，也是实测真正跑起来的那条。它把质心位移乘固定系数换成逻辑像素用于平移，把两指间距的帧间比值用于缩放（比值无量纲，不需要知道触摸板尺寸，间距过小的帧按噪声丢弃）。两条规则约束它：

- **一笔只做一件事。** 连续 5 帧的间距变化要主导质心位移、且方向一致，才认定为捏合；认定之后这笔手势**保持**为捏合，平移从那一刻起不再投递，直到双指离开。抖动会正负交替，捏合不会，所以抖动仍不会被误判。
- **轴向由两指连线的角度决定。** 各轴间距的相对变化不可靠——基值小的那个轴会把手的轻微旋转放大成很大的相对变化，噪声反而压过意图。改用连线相对水平轴的角度后与基值无关：0° 到 30° 只缩 X，60° 到 90° 只缩 Y，中间 30° 到 60° 缩双轴。角度先做平滑，连续 3 帧落在同一档才定案，定案后整笔不变。角度在判出之前不投递缩放，但参考值继续跟随，所以定案瞬间不会跳。

轴结果由 `EditorTouchpadPointerSource::currentZoomAxes()` 发布，控制器在应用原生手势时读取，两个轴各自独立乘，只缩 X 时 Y 的比例恒为 1。

两条路产出的都是同样两种 Qt 事件，`EditorWheelController` 无需区分：平移是带 `pixelDelta` 与滚动相位的 `QWheelEvent`，缩放由 `Begin`、`Zoom`、`End` 三段 `QNativeGestureEvent` 组成。

触摸板专用的 `ProcessPointerFramesInteractionContext2` 与 `BufferPointerPacketsInteractionContext2` 才是文档指定的触摸板入口，它们能带上 `POINTER_TYPE_INFO` 的接触几何。但这两个函数只以无名序号 2507、2508 导出，任何已装 SDK 的头文件都没有声明，`ninput.lib` 里也没有符号，因此当前无法链接，只能按序号 `GetProcAddress`。升级它们的前提是拿到一块会报告接触面积的触摸板，用于比对识别结果是否真的变化。

处理逻辑收口在 `EditorWheelController`，Legacy 与两个 RHI 后端的 `event()` 调用同一份实现，不要在各视图复制。只有落在已登记视图上的双指帧会被消费，光标在别处时消息原样放行，系统仍按滚轮处理，侧栏与列表因此保持自己的滚动手感。只有单触点的帧一律放行，那是光标移动而不是手势。

平移：

- `pixelDelta` 即时改视口，并按最近一段时间的位移记下速度；
- `ScrollEnd` 用与双指平移同一套衰减做松手滑行（间隔 16 ms、衰减 3.6/秒、低于 20 px/s 停止），不另起一套手感；
- 新的滚轮、原生手势或鼠标按下停掉滑行；
- `ScrollMomentum` 相位是系统自己在滑：只应用这些增量，不再启动编辑器的滑行，避免两段惯性叠加。

捏合：

- 处理 `BeginNativeGesture`、`ZoomNativeGesture`、`EndNativeGesture`，倍率采用系统提供的缩放量，锚点是事件位置映射到控件后的 x 和 y。
- 轴向按事件来源分两种。来自 `EditorTouchpadPointerSource` 的手势读它发布的夹角判定，两个轴各自独立乘。来自 Qt 触点的推手（触屏与 macOS 触摸板）沿用 `EditorTouchGesture` 的累计对数缩放量、阈值与主导轴比例，判定前暂存原生缩放量，判定后一次应用，手势内保持选定的轴。只有原生手势、没有触点的平台保留原有双轴缩放。
- `EndNativeGesture` 不启动任何惯性。缩放随手指停下，只有平移会在松手后滑行。
- `BeginNativeGesture` 停掉进行中的平移惯性。触摸取消、窗口隐藏和失焦清除触点与尚未应用的缩放量，下一次手势重新判轴。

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
- 一次手势只做一件事。`EditorTouchpadGestureLock` 保证缩放成立之后手势内不再平移，缩放是终态，平移无法把已经成立的手势改回滚动。单测覆盖滚动定格、锁定、缩放期丢平移、缩放可反向且不回到滚动。
- 抬手帧结束手势。两指同帧抬起（记录仍在、`POINTER_FLAG_UP` 置位）的那一帧发出 `ScrollEnd` 并启动滑行。慢速平移累计跨过初始死区后才开始滚动，被压住的位移随首帧发出。单测覆盖这两条。
- `ninput.lib` 参与链接，可执行文件静态导入 `NInput.dll`。识别器创建失败或对某块触摸板完全不回报时退回 `EditorTouchpadMotion`，两条路都产出同样的 `QWheelEvent` 与 `QNativeGestureEvent`。
- 光标不在已登记视图上时，双指手势保持系统滚轮行为。
- 触摸板原始触点独自到达时不能点击、拖动或移动视口。回归覆盖 X/Y/XY、触点与原生手势到达顺序、松手惯性、取消和下一次手势重新判轴。
- `ScrollEnd` 有编辑器惯性，`ScrollMomentum` 不叠加，新输入能停掉滑行。
- 吞合成鼠标看设备类型，不看 `source()`；自己的 `sendSyntheticMouse` 不会被吞掉。
- `isTouchDevice` 不含 `TouchPad`。
- 触控板用户回归确认平滑滚动、捏合与松手惯性正常。
- `package-dml-portable` 的 `DsEditorLite` 能配置并链接通过；TouchProbe 不提供 Direct Manipulation 开关，但提供触摸板能力窗口开关。
