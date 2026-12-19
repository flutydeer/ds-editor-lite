# 触摸与触控笔输入设计

本文记录主编辑区（钢琴卷帘、参数编辑器、轨道编排区）的多点触控与触控笔支持。目标平台是 Windows 触摸屏二合一设备。

> **状态**：已实施并经真机验证。**待优化项见第十一节**——其中"菜单开着时按侧键只关菜单、不擦除"（11-A）是已知且已被接受的行为，不是回归。
>
> **为什么两层写在一篇里**：触摸与笔共用同一套分层（纯逻辑状态机 + 控制器 + 视图接口），也共用同一个根因——平台会把输入**提升成第二条流**（触摸是合成鼠标，笔是右键 + `WM_CONTEXTMENU`）。分两篇写会把同一件事描述两遍，也会让"谁负责吞掉什么"变得难查。
>
> **证据来源**：全部 Windows 论断来自真机探测（Surface Pen + Windows 平板上的 `TouchProbe`）并逐条对照过 Qt 6.11.2 源码，不是推测；macOS/Linux 的结论**只来自源码推断，未在真机验证**，见第六节。
>
> **平台无关性**：触摸部分不依赖任何 Windows API，在任何有触摸屏的平台上同样生效。**唯一的例外是钢笔层的悬停期状态读取**——Qt 在悬停期丢弃笔杆侧键与反端标志，只能靠自己读系统消息，因此那一小块是 Windows 专属垫片（5.8），非 Windows 平台退化为没有悬停光标反馈，笔画语义不受影响。

## 一、输入分流

四类输入按设备自动分流，没有模式开关。

| 输入设备 | 处理路径 |
| --- | --- |
| 触摸（手指） | `EditorTouchController` 手势层，见第三节。平台自行合成的鼠标事件会被吞掉 |
| 触控笔笔尖 | 不做特殊处理。控件不接受 `QTabletEvent`，由 Qt 合成鼠标事件，走既有鼠标逻辑（与改动前完全一致，双击、悬停提示、光标形状都在 Qt 手里） |
| 触控笔反端 / 笔杆侧键 | `EditorPenController` 钢笔层：反端与"侧键+拖动"合成为带擦除意图的左键笔画，侧键原地点击合成为右键点击（上下文菜单），不适合擦除的工具整段吞掉，平台给侧键补的那份右键菜单也一并吞掉，见第五节 |
| 精密触控板 | Windows 支持原始触点时优先使用 Interaction Context，回退时由 `EditorTouchpadMotion` 按质心和两指夹角判定平移与缩放轴。其他平台使用 Qt 提供的滚轮与原生手势。平移可在松手后滑行，捏合在松手处停止并保留光标下的坐标 |
| 滚轮 | 既有离散滚轮逻辑，平滑与否由外观设置里的动画开关决定 |
| 鼠标 | 既有逻辑，完全不变 |
| 触摸（对话框和滚动容器） | Qt Quick 处理单指滚动与惯性，排序把手和调值控件各自处理拖动，见第十三节 |

**触摸只吞平台合成的那一半。** Windows 会把主触点提升为传统鼠标消息，`QWindowsPointerHandler::translateMouseEvent()` 原样转发，只打上 `Qt::MouseEventSynthesizedBySystem` 标记。真机日志证实：单指拖动同时产生完整的 `QTouchEvent` 流和一份 `mouse press/move/release dev=TouchScreen source=BySystem`。不吞的后果有两层——单指编辑跑两遍，双指导航时被提升的主触点仍在驱动交互层，于是一边缩放一边拖动内容。

**笔只接管平台映射错的两个输入。** Qt 对未被接受的 tablet 事件会自己合成鼠标事件（`QGuiApplicationPrivate::processTabletEvent`），用的是笔设备、标 `Qt::MouseEventNotSynthesized`，这条路对笔尖来说与真鼠标完全等价，因此笔尖继续走 Qt。反端上报的按键与笔尖一字不差（`button=Left buttons=Left`），侧键在接触期被 Qt 替换成右键，这两者才是必须自己翻译的。一旦一个笔画被接管，就必须接管到抬笔——接受 tablet 事件会让 Qt 停止为这个笔画合成任何鼠标事件。

### 不使用 Direct Manipulation

编辑器不链接 Windows Direct Manipulation。`Activate(hwnd)` 只把窗口登记进 DM 的管线，问题出在两处。viewport 处于 `RUNNING` 或 `INERTIA` 时 DM 自己做命中测试，命中区域的输入应用再也看不到。`SetContact` 之前必须 `DeferContact`，漏掉则指针帧停在按下位置。即使按文档补上 `EXPLICITHITTEST` 与 `INPUT` 模式，DM 仍在窗口与应用之间插入系统仲裁者与 delegate 线程，而它提供的识别能力 Interaction Context 已经全部提供且不碰窗口，所以触摸板的平移与捏合改由 Interaction Context 尝试识别，它不认的触摸板由 `EditorTouchpadMotion` 接管，投递与松手滑行仍归 `EditorWheelController`。设置兼容与不可回退的约束见 `docs/design/input-device-routing-design.md`。

### 必须吞掉平台合成的鼠标事件

接受 `QTouchEvent` 只能挡住 Qt 自己的触摸转鼠标合成，挡不住操作系统的。因此 `EditorTouchController::handleEvent()` 除了触摸事件，还要拦截鼠标事件，并按事件携带的设备种类决定去留。不看 `source()`：它在 Windows 上是粘滞的，触点之前若有鼠标或触摸板的 `WM_POINTER`，被提升的触摸鼠标会以 `MouseEventNotSynthesized` 进来，两指操作里会跑出一路幽灵拖拽。判据是：

- `TouchScreen`：平台从我们正在处理的那路触摸提升出的重复鼠标，接受并吞掉
- `Mouse`：放行，走既有鼠标路径
- `TouchPad`：放行。双指手势由原生指针源消费，经 Interaction Context 识别后交给 `EditorWheelController`，不进手势层
- 笔设备：放行，由钢笔层处理

手势层自己合成的鼠标事件也携带触摸设备，但由 `sendSyntheticMouse` 同步发送，发送期间用成员标志放行，不会吃掉自己的按下、移动与抬起。

只在编辑器控件内吞。应用其余部分照旧收系统合成的鼠标事件，因此按钮、菜单、轨道列表的触摸操作和长按右键都不受影响。

Qt 平台插件另有 `-platform windows:nomousefromtouch` 可以全局关掉系统合成。没有采用：按设备种类吞掉已把重复流限制在编辑器控件内，而全局开关会改变整个应用的触摸菜单行为（对话框与文本框的长按菜单仍依赖平台那份右键，见第十二节），收益不抵回归面。

被吞掉的只有鼠标事件。Windows 长按转右键补的那一份 `QContextMenuEvent` 要放行，它正是长按菜单的来源，见第三节。

## 二、分层结构

触摸三件套与钢笔层四件套都在 `src/app/UI/Views/Common/` 下。

```
EditorTouchGesture      纯逻辑手势状态机，不依赖控件，可单测
EditorTouchController   把手势翻译成合成鼠标事件或视口操作，绑定到具体控件
EditorTouchTarget       编辑器视图需要向手势层提供的接口
EditorPointerUtils      "这是手指还是鼠标"的共享判定，兼两类指针流的全局标记

EditorPenStroke         纯逻辑单笔画状态跟踪（笔只有单点，不是手势识别器），可单测
EditorPenController     接受 tablet 事件、跟踪笔画、合成鼠标事件，绑定到具体控件
EditorPenTarget         视图向钢笔层回答"当前工具允许橡皮做什么"，并给出两张策略表
EditorPenHoverWatcher   悬停期状态垫片：接口一套，实现两份（Windows 读原生 WM_POINTER，
                        其他平台从悬停的 QTabletEvent 取）
EditorSystemGestureSuppressor
                        系统按压手势垫片：接口一套，实现两份（Windows 应答原生
                        WM_TABLET_QUERYSYSTEMGESTURESTATUS，其他平台空实现）
```

`EditorTouchTarget` 与 `EditorPenTarget` 由同一批视图实现，因此两套后端各只有一处策略表：

| 实现者 | 说明 |
| --- | --- |
| `TimeGraphicsView` | Legacy 后端的公共实现。触摸的导航部分对全部子类通用；钢笔层在基类回答"不响应" |
| `PianoRollGraphicsView` | 覆盖触摸的命中三态判定与空白拖动策略；覆盖笔的工具策略表 |
| `TracksGraphicsView` | 覆盖空白拖动策略与中止逻辑，命中三态沿用基类 |
| `ParamEditorCanvas` | 触摸永远工具驱动；笔的工具策略表 |
| `PianoRollRhiWidget` | RHI 钢琴卷帘，两类都覆盖 |
| `TracksRhiWidget` | RHI 轨道编排区，两类都是"不响应" |

接入点一一对应，共四处：

| 位置 | 文件 | 说明 |
| --- | --- | --- |
| Legacy 全部视图 | `TimeGraphicsView.cpp:141`（构造）、`:392`（`viewportEvent()`） | 两个控制器都装在这里，因此钢琴卷帘、参数编辑器、轨道编排区一次覆盖 |
| RHI 钢琴卷帘 | `PianoRollRhiWidget.cpp:3064` | RHI 侧逐个控件构造 |
| RHI 轨道编排区 | `TracksRhiWidget.cpp:162` | 同上 |
| RHI 基类入口 | `EditorRhiWidget.cpp:722`（`event()`） | 与触摸一致，在子类 `event()` 里分发 |

### 触摸：手势状态机

`EditorTouchGesture` 只接收触点 id、控件坐标和毫秒时间戳，返回一串意图。它识别：

- 点按与双击
- 超出 tap slop 的拖动
- 超时未移动的长按
- 双指导航（平移加两轴捏合）

关键的时序约定：**导航更新必须每个触摸事件 flush 一次**。`moved()` 在双指阶段只记录位置，真正的平移量和缩放系数由 `flushNavigation()` 产出。如果按触点逐个计算，两指同向平移时先动的那根手指会让跨距先缩后涨，表现为一次可见的缩放抖动。

### 触摸：合成鼠标事件

单指编辑不改动任何既有交互状态机，而是翻译成 `QMouseEvent` 发给控件。事件携带原始触摸设备指针，因此代码可以通过 `EditorPointer::isTouchDevice()` 反查来源。

`QGraphicsView` 的鼠标事件从 viewport 进入，所以 Legacy 后端的合成事件发给 `viewport()`，RHI 后端发给控件自身。钢笔层的合成事件目标与此完全一致。

## 三、触摸手势定义

### 单指

| 场景 | 钢琴卷帘 | 轨道编排区 | 参数编辑器 |
| --- | --- | --- | --- |
| 点按对象 | 选中 | 选中 | 工具驱动 |
| 点按空白 | 取消选择 | 取消选择 | 工具驱动 |
| 双击 | 与鼠标双击一致 | 与鼠标双击一致 | 工具驱动 |
| 拖动已选中的对象 | 移动 | 移动 | 工具驱动 |
| 拖动已选中对象的边缘 | 改长度（音符上另有把手框，见下） | 伸缩 | 工具驱动 |
| 拖动未选中的对象 | 平移视口 | 平移视口 | 工具驱动 |
| 拖动空白 | 平移视口 | 平移视口 | 工具驱动 |
| 长按对象 | 上下文菜单 | 上下文菜单 | 无 |
| 长按空白不动 | 上下文菜单 | 上下文菜单 | 工具驱动 |
| 长按空白后拖动 | 框选 | 框选 | 工具驱动 |

空白拖动的归属由当前工具决定。钢琴卷帘处于 `Select` 时空白没有可操作的内容，单指拖动平移视口。工具栏显式选中画音符、擦除、切割、区间选择、画音高、烘焙音高、调制音高、锚点编辑中的任何一个时，显式工具优先，单指拖动与鼠标拖动完全一致——**创建音符和用鼠标一样需要先切到绘制音符模式**。

上表的"参数编辑器"列与钢琴卷帘的音高工具随通用页的**「用手指绘制参数」**（默认关）变化，见本节的「手指只做导航」。

点按永远直通交互层，不会被当成拖动。手势层用 `Event::tap` 标记区分，因为按下和抬起是同一批事件发出的，只看"有没有命中内容"会把轻点空白误判成平移的起点。

### 先选中才能拖动

**手指只能拖动它已经选中的对象。** 落在未选中的音符或剪辑上时，拖动做的事情和落在空白上完全一样，也就是平移视口。

理由是命中面积。手指比鼠标粗得多，钢琴卷帘里音符又密，凡是想滚动视图的手势有很大概率压在某个音符上。如果按下即可拖动，浏览工程这件事就会不断误改音符长度和音高。规则改成"点一下选中，再拖才移动"之后，单指滚动配双指缩放可以放心地在音符堆里穿行，代价只是编辑某个对象要多点一下。这与 FL Studio Mobile 的处理一致。

判定统一由 `EditorTouchTarget::touchContentAt()` 给出三态：

| 返回值 | 含义 | 拖动结果 |
| --- | --- | --- |
| `None` | 空白画布 | 由 `touchBlankDragAction()` 决定 |
| `Unselected` | 有对象，但这根手指得先把它选中 | 同空白，即平移视口 |
| `Selected` | 手指可以直接拖动的对象 | 交给既有鼠标状态机 |

`Selected` 有两个来源：对象本身处于选中态，或者当前有显式工具占用了它。显式工具优先的规则在这里和空白拖动保持一致——绘制、擦除、切割等模式下音符照旧一按即拖，不需要先选中。

三态只影响拖动。点按、双击和长按仍然一律直通交互层，所以点按未选中的音符正常选中它，长按未选中的音符正常弹出上下文菜单。

### 音符缩放的把手环（触摸专有）

手指没有悬停。鼠标与笔在音符边缘看到的是 `SizeHorCursor` 与 `EditorPointer::resizeTolerance()` 撑出来的 8 像素抓握区，手指看不到任何提示，而音符矮的时候边缘就在一两个像素之外。**选中一个音符时给它套一圈剪辑式的环**，形状与 iOS 剪辑把手同一套读法：

- 框的本质是**一个环**：外圈一个圆角矩形，中间挖掉一个音符大小的洞；
- **洞的四边压在音符的可见边缘上**（`EditorItemGeometry::notePaintRect()` 那条边），因此环带整个位于音符之外；
- **环带四边不等厚**：左右两条竖带（`sideBandWidth = 16`）是手指抓的把手，上下两条横带（`capBandWidth = 2`）只把框闭合起来、尽量不压到相邻行；
- 只在外沿描一道细线，内沿不描，由音符自己的边框收边。外沿圆角取 `内圆角 + capBandWidth`，横带绕过圆角时厚度不变；
- 两条竖带正中各有一根 1dp 宽的灰色握把指示线，高取环高的三分之一（`gripWidth` / `gripHeightRatio`）；
- 抓握区 = 竖带区（外侧 `grabExpansion`）∪ 既有容差区（内侧 `resizeTolerance()`），也就是手指抓的是左右两段竖带。

第一个版本把这里读成了"细框线 + 两根把手"，画出来的线正好落在音符内侧，被近白的选中音符填充吃掉，看上去只剩两根贴在音符两端的套子。真机截图逐像素核对后改成现在的环。**深色主题的选中音符填充接近白色**（`#E3ECFF`，浅色系底色调亮 0.15），任何压在它上面的白色装饰都不可读，这也是"框必须整体落在音符之外"的硬理由。

几何、可见性判定与命中判定集中在 `src/app/UI/Views/ClipEditor/PianoRoll/NoteHandleGeometry.h`，两套后端共用同一份纯函数，`TestPianoRollInteractions` 直接断言它。环的上下两条横带**只负责好看，不参与命中**：它们探到音符所在行之外，若算进命中区，手指按在音符正上方的横带里就会命中这个音符，而按下位置解析出的行是上一行，拖动会先让音符整行跳一格。左右两条竖带的横向范围本来就落在缩放容差里，命中它必定解析成左/右缩放。

**只在触摸下画。** 鼠标与笔的悬停光标已经说明了同一件事，多一层常驻装饰只会妨碍阅读。这需要一个新的进程级状态——`EditorPointerUtils` 里的**触摸编辑提示态**（`touchAffordanceActive()` / `latchTouchAffordance()` / `clearTouchAffordance()`）：

| 时机 | 动作 |
| --- | --- |
| `EditorTouchController::sendSyntheticMouse()` 发出合成按下 | 置位。发出**之前**置位，所以这一次按下引起的选中变化就已经带着环 |
| 同层收到非触摸设备的鼠标事件（`swallowForeignMouseEvent`） | 清除 |
| 同层收到 `HoverMove` / `HoverEnter` / `HoverLeave` | 清除，且从不消费（QGraphicsView 的图元悬停与钢笔层都要它） |

置位的是**合成按下这一刻**而不是手势结束，长按被消费掉的手指从不发合成按下，因此不会为一份上下文菜单凭空画出环。清除只看设备类型，鼠标、触控板与笔的合成鼠标流都算精确指针。清除本身不触发重绘，两个后端在各自的鼠标事件入口比对一次状态再补重绘（Legacy 同步叠加层，RHI 补一次快照）。

**其余可见性规则**（`NoteHandleGeometry::frameVisible()`）：恰好选中一个音符（多选沿用既有选中高亮，现有缩放本来也只作用于按下那一个音符）、当前是音符类工具（选择 / 区间选择 / 画音符，与 RHI 的 `noteEditingEnabled()` 同一集合）、目标音符没有打开内联歌词编辑。

**命中优先级是环带在前，音符本体在后（提示态下）。** 环带是画出来的抓手：相邻音符一旦压住环带，本体扫描总会先命中未选中的邻居，排在后面的环带兜底就永远轮不到，抓手会退化成平移画布。因此压在环带上的邻居让位，改由环带之外的本体部分选中——代价是邻居被环带盖住的那 16 像素选不中，手指得落在它自己的本体上。环带只在提示态为真时参与命中，所以鼠标与笔的命中结果与加环之前逐点相同。

两套后端的落点：Legacy 是 `NoteHandleOverlay`（顶层场景图元，z=3.5，只持有音符的模型矩形，音符删除不会留下悬垂引用，环用一条奇偶填充路径一次画成），RHI 是 `appendNoteHandles()`（用带宽等于环厚的一次 `appendRoundedRectStroke` 画带，再用一次细描边画外沿），排在 `appendClipMask()` 之后、播放头指示之前画进快照。

### 手指只做导航（「用手指绘制参数」关闭时）

通用页「笔和触控」卡片里的**用手指绘制参数**（`general.drawParamWithFinger`，默认关）关掉之后，参数面板（`ParamEditorCanvas`）与钢琴卷帘的五个音高工具（画音高、锚点编辑、擦音高、烘焙音高、调制音高）把手指降级为纯导航指针：

| 手指动作 | 结果 |
| --- | --- |
| 拖动 | 平移视口 |
| 轻点 / 双击 | 什么也不做 |
| 长按不动 | 上下文菜单 |
| 长按后拖动 | 平移视口（因为手指不得编辑，补发合成按下那一步对平移流跳过） |
| 双击 | 与轻点相同：不产生合成事件 |
| 双指 | 完全不受影响，导航路径一行未改 |

范围限定在"画参数/音高曲线"这件事上：

- 参数编辑器只在**非说话人混音**时生效（`m_speakerMixMode` 下手指仍按工具操作，那是另一套编辑面）；
- 钢琴卷帘只覆盖五个音高工具，音符类工具（画音符、擦音符、切割）与区间选择**一律不变**——它们存在的意义就是被拖拽；
- 笔与鼠标不走这条链路，任何情况下都照旧使用当前工具。

轻点"什么也不做"是刻意取舍，而不是漏改：曲线与音高锚点都没有"先点选再拖动"这一类需求，轻点直通交互层就只是一次落点或锚点编辑，正是这个开关要拦下的行为。

实现上有两点不能想当然：

1. **只改 `touchBlankDragAction()` 挡不住全部路径。** `EditorTouchController::onSingleBegin()` 里"轻点"与"长按"两条路本来就绕过它（`tap` 一律直通交互层，见上一节），而钢琴卷帘在显式工具下 `touchContentAt()` 对任何落在音符上的位置都返回 `Selected`，同样会绕过它。所以新增了更强的判据 `EditorTouchTarget::touchFingerEdits()`（默认 `true`），只有它返回 `false` 才把整条单指流降级为导航。
2. **分流被抽成了纯函数。** `EditorTouchTarget::fingerStreamFor()` 是五值决策表（`Consumed` / `Pan` / `DeferredPan` / `Synthetic` / `DeferredSynthetic`），输入是 `touchFingerEdits()`、`tap`、`fromLongPress`、`touchContentAt()`、`touchBlankDragAction()`，由 `src/tests/TestTouchGestures` 无头覆盖——旧策略（手指可编辑）与开关关闭策略都在同一张表里断言，避免回归。

**参数面板的水平分量要转发给钢琴卷帘。** 参数面板的水平位置本来就归钢琴卷帘所有（第 2 节：`PianoRollEditorView` 把 `scaleX` 与 `horizontalBarValue` 同步给参数面板，Shift+滚轮也转发给钢琴卷帘）。手指平移若只写参数面板自己的滚动条，曲线会与上方音符错位，因此水平分量经 `horizontalPanRequested(double)` 交给钢琴卷帘执行、参数面板再跟随；转发的是**增量**而不是值，否则参数面板较小的滚动范围会把钢琴卷帘的可滚动范围夹小。垂直分量仍由参数面板自己处理（该方向本来没有滚动余量）。钢琴卷帘自身的平移不需要转发，它持有这条时间轴的水平位置。

各后端的实现：Legacy 侧 `TimeGraphicsView` 取最上层带 `ItemIsSelectable` 的图元读它的 `isSelected()`，覆盖轨道编排区和其余子类，钢琴卷帘另外把发音标签归到它所属的音符上。RHI 侧钢琴卷帘查 `appStatus->selectedNotes`，轨道编排区查 `ClipSnapshot::selected`。

### 双指

双指在任何状态下都是导航，两轴独立：

- 平移跟随两指质心
- 横向捏合缩放时间轴，纵向捏合缩放键高或行高
- 缩放锚点是质心，不是鼠标光标位置

**主导轴锁定**：一次双指手势内只允许一个方向缩放，除非两个方向的幅度接近。判定用累计对数缩放量，`|ln fx|` 超过阈值且超过 `|ln fy|` 的 `axisLockRatio` 倍时锁定横向，反之锁定纵向，两者接近时两轴同时放开。锁定在手势结束前不再改变，避免后半程手指走偏就开始缩放另一个轴。

判定发生的那一帧会用累计对数量补齐（`exp(ln 累计)`），锁定前积累的位移不会被丢掉。

**第二指落下会中止进行中的单指操作**。中止走 `cancelTouchPointerInteraction()`，各后端复用自己已有的"放弃编辑"路径（`discardAction()` / `abortPointerInteractions()` / `discardDrag()`），不会提交半截编辑。

**双指在任何状态下都能起手，包括手上还留着上一次手势的手指。** 手势结束后剩下的那根手指处于 `Settling`，它自己不能再发起编辑（否则抬手的过程会变成一次拖动），但只要第二根手指落下就立刻进入导航。少了这一条，一次被消费掉的长按或者上一次捏合残留的手指会把后续所有双指手势堵死，直到整只手离开屏幕。

**每个触摸事件都用平台上报的触点集合校准一次内部状态**（`syncActivePoints()`）。Qt 漏送一次 release（丢失的抬起、抓取转移）本来会让状态机永久卡住，校准让它在触点归零时无条件回到 `Idle`。

### 状态机不能有死角

双指导航有两处会彻底卡死，表现都是手指还在屏幕上但视图纹丝不动，要整只手抬起来重来。

**一、多余的手指落下之后，原来那两根抬起一根。** 第三根手指（休息的拇指、手掌边缘）不打断进行中的手势，但它会进入触点表。等原来的一对里有一根抬起时，导航结束，剩下两根手指让状态落到 `Settling`，而 `Settling` 只认新的按下，不认移动。于是屏幕上明明有两根手指，却什么都不会发生。

改法是导航结束时如果还剩至少两根手指，就地把手势交接给它们，重新 `beginNavigation()`。交接的那一次 `NavigationEnd` 不带速度，免得交接顺手甩出一段惯性。剩一根手指时照旧落到 `Settling`，单根手指本来就不是导航。

**二、手势中途丢状态，手指却没离开。** `TouchCancel`、指针捕获转移、送给别的控件的按下，都会让状态机清空触点表。此后这些手指报上来的是 `Updated` 而不是 `Pressed`，而 `moved()` 只认识自己见过的 id，于是这几根手指到抬起为止一直是死的。

改法是**收养**：控件收到任何一个不是 `Released` 而状态机又不认识的触点时，先按一次 `pressed(..., adopted = true)` 把它接管过来，再照常处理。`adopted` 标记只影响两件事——不触发长按，不参与双击——因为这根手指已经在屏幕上待了多久无从得知。双指的场景里，收养第二根手指会直接触发 `NavigationBegin`，导航在下一个事件就恢复了。

这两条都有单测（`liftingOneOfThreeFingersHandsNavigationToTheRest`、`anUnknownFingerIsAdoptedInsteadOfIgnored`）。

**平移抬手带惯性**。惯性只作用于平移，不作用于缩放。速度用指数平滑估计，衰减是帧率无关的 `exp(-decay * dt)`，低于阈值即停止。单指平移空白（轨道编排区）同样带惯性。

### 长按菜单由应用自己拥有

长按落在对象上时，手势层把这根手指标记为已消费，不让它拖动脚下的对象，同时记下"欠一份菜单"，等这根手指离开屏幕再弹。

**为什么要自己弹。** Windows 原生按压手势（按住出半透明方块、松开补一份右键）的代价是方块、约 1 秒的系统阈值、两套互不通气的判定与第二条输入通道。关掉它只有一条有效路径：应答 `WM_TABLET_QUERYSYSTEMGESTURESTATUS` 返回 `TABLET_DISABLE_PRESSANDHOLD`（这也是 MFC 的默认姿势）；legacy 手势栈的 `SetGestureConfig` 对 WM_POINTER 窗口完全无效——按压手势不在那套栈上，`WM_GESTURE` 从未出现。这条查询在每次 `WM_POINTERDOWN` 后毫秒级到达，触摸与笔都问，一条应答同时关掉触摸的方块、触摸长按补的右键与菜单、笔尖长按的圆环。`EditorSystemGestureSuppressor` 是无状态的进程级垫片（形状照 `EditorPenHoverWatcher`）：Windows 实现是一份 `QAbstractNativeEventFilter`，看到查询就写回应答并返回 true，其他平台空实现；`EditorTouchController` 构造时把宿主控件交给它（`addWindow()`），过滤器首次调用时装上、永不卸载。长按因此回到应用手里：450 毫秒静止即判定（`EditorTouchGesture::Config::longPressMs`）。

垫片**只应答触摸层认领的编辑器窗口**：查询送到触点所在窗口，垫片用 `GetAncestor(hwnd, GA_ROOT)` 取根窗口与已认领控件当时的 `window()` 比对，编辑器窗口的原生子窗口覆盖得到，对话框与服务窗不在其中，面板拖出成浮动窗口也跟着走。理由是这个应答会同时拿走"长按弹右键菜单"这条在别处唯一的长按入口（文本框的复制粘贴靠它），不能全应用生效。

**为什么在抬手时才弹。** 判定的时刻与弹出的时刻分开：判定在 450 毫秒（这时就把手指作废，它不再能拖动对象），弹出在所有手指离开屏幕的那一刻。按住途中弹出会把随后的抬手交给菜单——`QMenu` 带鼠标抓取，抬手落在菜单上就是一次选择，会误触手指底下的那一项。松手再弹也正是系统原来的时序，用户已经习惯。

**投递用 `QCoreApplication::postEvent()` 而不是 `sendEvent()`**：上下文菜单通过 `exec()` 起嵌套事件循环，在触摸事件派发过程中同步弹出会卡死手势流。

平台没有这类手势的地方（非 Windows）不需要任何兜底：判定与弹出都是我们自己的，`EditorSystemGestureSuppressor` 在那里的实现是空的。

**已知缺口与不做的事**：按住期间屏幕上没有任何视觉反馈（系统方块已随垫片关掉）。低成本的补法是"判定时刻给视觉信号、菜单仍在抬手时弹"；任务栏同款的"阈值即弹"与 Qt 弹窗模型冲突——活动 popup 存在时编辑器收不到那根手指的合成流（触摸事件先被转发给 popup，编辑器窗口忽略触摸后 Qt 合成鼠标、再被整体改投给 popup，绕过吞事件判据），要做必须配一个吞掉该触点两条合成流的全局输入守卫，回归面覆盖每一类菜单，没有明确需求前不做。

### 没要过的平台菜单仍然必须吞掉

系统那份长按已经被关掉，这一节由"主要路径"退化成**安全网**：万一某个平台仍然把接触提升成右键（用户改过控制面板开关、换了一台机器、垫片没装上的窗口），规则照旧成立，不改。

两条来源要知道：触摸长按的菜单事件是 **Qt 自己合成的**——平台提升的右键 release 被窗口过程处理后返回 true，`DefWindowProc` 拿不到 `WM_RBUTTONUP`，`QWindowPrivate::maybeSynthesizeContextMenuEvent()` 据此合成 `QContextMenuEvent(reason=Mouse)`；笔则因平台插件对 pen 消息返回 false，走 `DefWindowProc` 的 `WM_CONTEXTMENU`。两条最终都以 `QContextMenuEvent(reason=Mouse)` 到达控件，一条判据同时覆盖。

Windows 的长按转右键只看它自己的判定，不看我们把这根手指用在了什么地方。空白长按在这里是框选，抬手时它照样补一份 `QContextMenuEvent`，于是框选完成的同时弹出菜单。

更糟的是它还会连带卡住框选矩形。菜单和触摸抬起的消息顺序没有保证，菜单先到时 `contextMenuEvent()` 里的 `exec()` 会起嵌套事件循环，弹窗抓走指针，随后的 `TouchEnd` 被投递给弹窗而不是编辑器控件。手势层收不到抬起，状态停在 `Single`，半透明的框选矩形留在场景里，要等下一次触摸被 `syncActivePoints()` 校准掉才消失。

规则因此收紧为：**触摸拥有上下文菜单期间，只有我们自己要过的那一份放行。**

- `m_contextMenuExpected` 在**我们自己投递**菜单的那一刻置位（`raiseContextMenu()`），被真正送达的菜单事件清掉。
- `touchOwnsContextMenu()` 判定这一份菜单能不能归因到手指：手势进行中，或者距最后一个触摸事件不足 600 毫秒。真实鼠标右键和笔的侧键不在这个窗口里，照旧放行。
- 归因到手指但没要过的，一律 `accept()` 吞掉。

放行的那一份如果撞上还在进行的合成流，先把流取消再放行，免得嵌套事件循环把释放事件吃掉。

> 笔那条流是同一个根因的另一个化身，但它的判据完全不同（侧键、`reason()`、时间戳），见 5.5 与 5.6。那一条**不是**本节的产物，与按压手势无关，垫片不影响它。

### 空白长按：不动是菜单，动了是框选

吞掉平台菜单会顺带吃掉空白处的上下文菜单（粘贴、新建轨道等），所以空白长按要能同时通向两种结果。

做法是**延后合成按下**。长按落在"平移领地"的空白上（`touchBlankDragAction()` 为 `Pan`）时，`SingleBegin` 不立刻发合成按下，只记住位置：

- 手指移动超过 `longPressSlopPx` 才补发按下，并且按在最初按住的位置上，框选矩形的锚点因此不会偏移到越过阈值的那一点。
- 手指一直没动就抬起，说明这是一次按住不放，从头到尾没有按下过，改为要一份上下文菜单。选中状态不受影响，不会被一个零尺寸的框选清空。

显式工具占用空白时（画音符等）不延后，按下照旧立即发出。

## 四、配套修复

触摸引入后有两处旧代码的隐含假设不再成立。

**`QCursor::pos()` 不跟手指走。** 边缘自动滚动的定时器回调原本每帧读光标位置。现在三个视图各自记录 `lastPointerPosition`（在 `mousePressEvent` / `mouseMoveEvent` / `mouseReleaseEvent` 里更新，因此合成事件自动覆盖），定时器改读它。同一条假设还坑了拖拽 tooltip 的定位，见第十六节。

**`QGuiApplication::mouseButtons()` 在触摸拖动时恒为 `NoButton`。** 边缘自动滚动用它做"按键已松开"的安全网，触摸下会立刻自我解除。改用 `EditorPointer::isPointerPressed()`，它同时看真实鼠标键和活跃的合成触摸流。

**命中容差**。手指的命中精度远低于鼠标，`EditorPointer::resizeTolerance()` 在触摸流活跃期间把 `AppGlobal::resizeTolerance` 放大到 2.5 倍。两套后端的音符和剪辑边缘判定都改用了它。

## 五、触控笔

笔在编辑器里原本的身份就是鼠标：控件不接受 `QTabletEvent`，由 Qt 合成鼠标事件走既有逻辑。这带来两个说不通的行为：

- **反端（笔尾）在画，而不是在擦。** 平台把反端也报成左键，Qt 合成的鼠标事件与笔尖完全一致。
- **笔杆侧键等于右键**，于是"侧键+拖动"一路把右键菜单拖出来，而按需求它应该擦除。

目标是把笔的三种物理输入映射到编辑器已经存在的语义上，**不引入新的编辑概念，也不改触摸路径**：

| 物理输入 | 期望行为 |
| --- | --- |
| 笔尖 | 与鼠标完全一致（今天的默认行为） |
| 反端 | 橡皮：可擦除的东西擦除，不适合擦除的工具不响应 |
| 侧键 + 落笔拖动 | 橡皮（同反端） |
| 侧键 + 原地点击、无位移 | 右键菜单 |
| 反端悬停（未接触） | 光标变橡皮，与 OneNote 一致 |
| 侧键悬停按下（未接触） | 光标提示擦除，与 OneNote 的套索提示同理 |
| 笔尖长按（无侧键） | 什么都不做；系统的圆环动画目前无法消除，见 5.1 第 5 条 |

覆盖范围与触摸一致（见第一节分流表与第二节接入点），Legacy 与 RHI 两套后端。**平台范围：Windows 先落地（只有它有真机数据），macOS/Linux 的代码分支同期写入但标注为未验证、不宣称支持**，见第六节。

### 5.1 真机实测基线

#### 平台上报（Surface Pen，设备名 `wmpointer`）

| 手势 | 平台上报 |
| --- | --- |
| 笔尖悬停 | `QInputDevice` 才注册（**惰性**，启动枚举不到）；`tablet move ptr=Pen pressure=0`，同时派生鼠标 move |
| 笔尖落笔画线 | `tablet press ptr=Pen button=Left buttons=Left pressure>0`，同时派生鼠标 press |
| 反端画线 | 首次使用才注册**第二个 `QInputDevice`**（`ptr=Eraser`，同 `systemId`）；`press ptr=Eraser button=Left buttons=Left` |
| 侧键 + 拖动 | `press ptr=Pen button=Right buttons=Right pressure>0`（**不含 Left**） |
| 侧键 + 点击 | 与上行**完全一样**，平台不区分拖动与点击 |
| 侧键在笔画中途按/松 | 产生**自相矛盾的额外 press/release**：`press button=Left buttons=Right`、`release button=Left buttons=Left` |
| 悬停中按侧键 | **Qt 完全不上报**（1.8 秒窗口内 Qt 侧只有 `tablet move` 472 条、`mouse move` 6 条，零 press、零 menu）；原生过滤器读得到 `barrel=on inContact=off` |
| 反端悬停（未接触） | 同上，Qt 不上报；原生过滤器读得到 `inverted=on inContact=off` |
| 笔尖长按 3.4 / 3.5 / 6.9 秒 | 系统圆环动画出现，但**不产生任何 `QContextMenuEvent`**，tablet 流不中断（圆环与触摸方块是同一个系统开关，见第三节） |
| 触摸长按 1.05–1.15 秒 | 系统补合成 `mouse press button=Right` + 真 `QContextMenuEvent`（垫片关闭后不再出现，见第三节） |
| 侧键点击/抬起 | 原生层额外产生一整套 `RBUTTONDOWN`→`RBUTTONUP`→`CONTEXTMENU`，与 tablet 事件无关，见 5.5 |

#### 与实现直接相关的五条结论

**1. 反端只能靠 `pointerType()` 分辨，不能靠按键。** 反端 press 报的就是 `button=Left buttons=Left`，与笔尖一字不差。判据只能取 `QTabletEvent::pointerType() == QPointingDevice::PointerType::Eraser`（该接口继承自 `QPointerEvent`，等价于 `pointingDevice()->pointerType()`）。

**2. 侧键按下时 `buttons` 里没有左键，不能用它判断笔尖是否落下。** Qt 的判据写死在 `qwindowspointerhandler.cpp`：

```cpp
if (pointerInContact && penInfo->penFlags & PEN_FLAG_BARREL)
    mouseButtons = Qt::RightButton; // Either left or right, not both
```

侧键按住期间 `pressure` 仍然大于 0，所以**接触状态一律用 `pressure` 判断**，`buttons` 只用来读侧键。

**3. 不能用 `TabletPress`/`TabletRelease` 当笔画起止。** 上面的实测显示侧键中途切换会额外吐出 press/release，其中 `press button=Left buttons=Right` 出现 9 次、`release button=Left buttons=Left` 出现 11 次（后者自相矛盾：报"松开左键"而 `buttons` 仍带左键）。笔画边界必须由 `pressure` 的零与非零给出，press/release 只能当提示。

**4. 接受 `QTabletEvent` 就能独占该笔画的鼠标流。** 实测 A/B 双向可复现：`event->ignore()` 时笔的每个笔画都带一份派生鼠标事件，`event->accept()` 后该笔画**零 mouse 事件**，取而代之是密集 tablet 事件。机制在 Qt 源码里是闭合的——`qwindowsintegration.cpp:211` 把 `platformSynthesizesMouse` 设为 `false`，于是 `qguiapplication.cpp:3033` 在**未被接受**的 tablet 事件上合成鼠标事件，用笔设备、标 `Qt::MouseEventNotSynthesized`。这与触摸合成分工明确：触摸合成是 `source=BySystem` + `dev=TouchScreen`，笔合成是 `source=NotSynthesized` + `dev=` 笔设备。`EditorTouchController` 现在"只吞 `source() != NotSynthesized`"的判据因此对笔天然放行，无需改动。

**5. 笔的长按与触摸的长按是同一个系统开关。** 笔尖按住 6.9 秒都不产生 `QContextMenuEvent`，只有视觉圆环（`DefWindowProc` 的 legacy 按压手势）。Qt 侧没有任何开关，开关在系统侧：应答 `WM_TABLET_QUERYSYSTEMGESTURESTATUS` 返回 `TABLET_DISABLE_PRESSANDHOLD` 一次同时关掉触摸的方块、触摸长按补的右键与菜单、以及笔的圆环，见第三节。

#### 悬停期侧键与反端：已确认可读（需原生过滤器）

侧键在悬停期的状态在系统层是存在的——OneNote 就是靠它把光标变成套索——但它过不了 Qt：结论 2 里那个 `pointerInContact &&` 让 `PEN_FLAG_BARREL` 在悬停期被直接丢弃，**任何纯 Qt 应用都读不到**（Krita 同样读不到，它的侧键判定也是 `buttons() & Qt::RightButton`）。

绕开方式是读原始消息。已在 `TouchProbe` 中实现并在真机验证（`PenRawStateFilter`：`QAbstractNativeEventFilter` 拦 `WM_POINTERUPDATE/DOWN/UP`，对 `PT_PEN` 指针调 `GetPointerPenInfo()` 读 `penFlags`），实测序列：

```
18:37:31.429 WM_POINTERUPDATE barrel=off inverted=off inContact=off   ← 基线，笔尖悬停
18:37:38.927 WM_POINTERUPDATE barrel=on  inverted=off inContact=off   ← 悬停中按下侧键
18:37:40.692 WM_POINTERUPDATE barrel=off inverted=off inContact=off   ← 松开侧键
18:37:58.199 WM_POINTERUPDATE barrel=on  inverted=off inContact=off   ← 再次按下，随后落笔
18:38:00.154 WM_POINTERDOWN   barrel=on  inverted=off inContact=on    ← 笔尖落下，状态连贯
18:38:03.626 WM_POINTERUP     barrel=on  inverted=off inContact=off
18:38:04.857 WM_POINTERUPDATE barrel=off inverted=off inContact=off   ← 抬笔后松开侧键
18:38:09.209 WM_POINTERUPDATE barrel=off inverted=on  inContact=off   ← 反端悬停，未接触即可读
```

三点结论：

1. **侧键在悬停期行为与修饰键一致**，按下即 `barrel=on`、松开即 `off`，`inContact` 始终为 `off`。
2. **反端在悬停期也能提前读到**（`inverted=on inContact=off`）。这比预期的多一条能力：反端此前只能靠 `QTabletEvent` 的 `pointerType()` 分辨，而那个设备要**首次接触才注册**；现在反端还没碰到屏幕就能知道，OneNote 那种"悬停即显示橡皮光标"因此可以做。
3. 同一时刻 Qt 侧确实一片空白（上表的 1.8 秒窗口统计），所以这**不是** Qt 能不能转发的问题，必须自己读消息。

代价是这一段要依赖 Windows API。开头那个"触摸不依赖任何 Windows API"的约定不适用于这一小块，因此实现上把它隔离成一个 Windows 专属的小垫片，非 Windows 退化为空实现，钢笔层本身不出现任何 Windows 类型（见 5.8 与第六节）。

### 5.2 设计决策

#### 已拍板事项

| # | 决策项 | 结论 |
| --- | --- | --- |
| 1 | 接管范围 | **只接管接触中的事件**，悬停交回 Qt 合成鼠标 |
| 2 | 不支持擦除的工具下 | **整段吞掉，什么都不发生**（音符分割、锚点编辑、调制音高、区间选择、参数变换） |
| 3 | 笔画中途才按下侧键 | **忽略**，本笔画仍按笔尖处理（侧键落笔瞬间锁定） |
| 4 | 悬停期光标反馈 | **本期做**（反端显示橡皮光标、按住侧键显示擦除光标），为此引入悬停状态垫片，见 5.8 |
| 5 | 反端"能擦"的范围 | **两类都擦**：音符选择下擦音符，画音高/擦除音高/描摹音高下擦参数 |
| 6 | 系统长按圆环 | **接受现状，不处理**（实测对笔只有视觉动画，无菜单事件） |
| 7 | 设置开关 | **不加**（笔没有"退回 Qt 默认合成"这个有意义的退回目标） |
| 8 | 跨平台范围 | **同时写入 Linux/macOS 分支**（按源码推断），标注未验证、不宣称支持 |

第 8 条决定了下面的结构：判据与垫片都按多平台组织，Windows 是唯一有真机验证的实现。

#### 决策细则

| 项 | 决策 | 依据 |
| --- | --- | --- |
| 接管范围 | **只接管平台映射错的那两个输入**（反端、侧键）的接触期 tablet 事件，一次接管管到抬笔；笔尖与全部悬停事件保持 `ignore()`，继续由 Qt 合成鼠标事件 | 悬停提示、光标形状、边缘自动滚动的 `lastPointerPosition`、双击、`isPointerPressed()` 的安全网全部继续照旧工作 |
| 笔画边界 | 由 `pressure` 从 0 变正 / 变回 0 给出 | 5.1 结论 3，press/release 不可靠 |
| 反端判据 | `pointerType() == Eraser` | 5.1 结论 1 |
| 侧键判据 | **笔设备上的非左键即侧键**，**落笔瞬间锁定**，整个笔画内不再改 | 5.1 结论 2；按键值各平台不同，写死 `RightButton` 会漏掉 X11（见 6.2）；笔画中途切换会产生假事件 |
| 侧键语义 | **延后合成按下**：落笔先只记位置，位移超过阈值才补发"擦除按下"，未超阈值就抬起则改为要一份右键菜单 | 与触摸层"空白长按：不动是菜单，动了是框选"完全同构，同一套模式已在真机验证可用 |
| 擦除意图的表达 | 不切换工具、不改工具栏按钮状态；用 `EditorPointer` 的全局意图标记 + 逐工具接线 | 全局标记是 `EditorPointerUtils` 既有先例（`isTouchStreamActive` 等）；切工具会让工具栏高亮跳动，且"不响应的工具"没法表达 |
| 各工具是否响应 | 由各视图从当前工具算出，见 5.4 第 6 条的策略表 | 需求来自每类工具的实际用途，不是平台限制 |
| 悬停期侧键与反端 | 垫片按"接口 + 两份实现"：Windows 读原生 `WM_POINTER` + `GetPointerPenInfo()`，其他平台从悬停的 `QTabletEvent` 取；只读取、不消费消息 | Qt 在悬停期丢弃 `PEN_FLAG_BARREL`/`PEN_FLAG_INVERTED`（5.1 结论 2 与上一小节），Windows 上没有别的入口 |
| 平台无关性 | 原生类型只出现在垫片的 Windows 实现里，`EditorPenController`、`EditorPenTarget` 与垫片接口不出现任何原生类型 | 触摸层刻意保持平台无关，这一小块做不到，只能隔离（第六节给出各平台差异与验证清单） |
| 合成事件目标 | 与触摸层一致：Legacy 发 `viewport()`，RHI 发控件自身 | `QGraphicsView` 的鼠标事件从 viewport 进入 |
| 触摸路径 | **一行不改** | 笔与触摸的设备、`source` 标记、接受策略三者都不相交 |

### 5.3 分层与接入点

`EditorPenController` 不做手势识别（笔只有单点），也不需要 `EditorPenGesture` 之类的新状态机——它只是一层状态跟踪加事件翻译。四个件的职责与四处接入点见第二节。`EditorPenTarget` 的实现者与 `EditorTouchTarget` 相同，因此两个后端各只有一处策略表。

### 5.4 设计细则

按输入分成的八条，前七条是行为契约，第八条是它们对既有行为的约束。

#### 1. 骨架与接入

`EditorPenController` 与 `EditorPenTarget` 两个件，在四个接入点置入并接进事件链（见第二节）。控制器只做两件事：判定"这次输入要不要接管"，以及把接管后的笔画翻译成合成鼠标事件；工具语义一概不在这里。

#### 2. 悬停保持穿透

```cpp
// 只有被接管的那两个输入才进钢笔层：笔尖与悬停都交回 Qt，悬停提示、
// 光标形状与双击因此完全不受影响。判定一次，管到抬笔。
const bool claimed = m_stroke.phase() != EditorPenStroke::Phase::Idle;
if (!claimed && !EditorPenStroke::needsTranslation(sample))
    return false;   // Qt 合成，钢笔层只看不动
```

`needsTranslation(sample)` = 反端（`pointingDevice()->pointerType() == Eraser`）或笔尖以外的按键（侧键）。抬笔那一帧的 `pressure == 0` 不会被误判为悬停：边界由 `EditorPenStroke::feed()` 按 `pressure` 判定，`TabletRelease` 即使压力为 0 也按已开始的笔画处理。

#### 3. 笔画状态与侧键锁定

`TabletPress` 时记录该笔画的既定属性：`pointerType`、侧键是否按下（**笔设备上的非左键即侧键**）、起点。整段笔画内这三项不再改变：

- 中途的 press/release 杂音一律忽略（5.1 结论 3）。这包括没被接管的笔尖笔画：控制器看到笔尖接触中，就把中途的 press/release 吞掉、move 照旧放行，笔尖拖动过程中按/松侧键的手感因此不变。
- **笔画中途才按下的侧键不改变语义**（决策 3）：这一段仍是笔尖笔画，不会中途变成擦除，也不会弹菜单。
- 接触状态由 `pressure` 独立跟踪，与上面三项无关。

#### 4. 反端 → 擦除意图

`pointerType == Eraser` 时置位擦除意图，并把该笔画合成为**左键**鼠标笔画（与笔尖同一条路径），由各工具按第 6 条的策略表决定响应与否。不合成右键——右键在参数编辑器里另有含义（`CommonParamEditorView.cpp:509-510` 右键即 Erase，但音符类 handler 会直接拒绝右键：`EraseNoteHandler.cpp:18`、`SplitNoteHandler.cpp:44` 都是 `if (event->button() != Qt::LeftButton) return;`）。

#### 5. 侧键：拖动擦除 / 点击菜单

落笔时若锁定为侧键按下，**先不合成任何按下**，只记位置与时刻：

- 位移超过阈值 → 在该笔画**原始起点**补发一次左键按下并置位擦除意图，随后照常转发移动（起点不能取越过阈值的那一点，否则擦除会从偏后的位置开始）。整段不再触碰右键，因此应用自己不会弹菜单。
- 一直未超过阈值就抬起 → 确认是侧键点击，改为合成一次右键 press/release，走既有的上下文菜单路径。

阈值取与触摸长按同一个 slop 常量，避免两套手势手感不一致。

**平台自己还有一条右键流**，接受 tablet 事件挡不住它，见 5.5。

#### 6. 各工具接线（两套后端各自一张策略表）

视图侧实现 `EditorPenTarget::penEraserAction()`，从当前工具算出结果：

| 当前工具 | 橡皮行为 | 触点 |
| --- | --- | --- |
| 音符选择 `Select` | 擦音符 | `EraseNoteHandler` 的擦除路径 |
| 擦除音符 `EraseNote` | 擦音符 | 同上（本工具已是擦除） |
| 画音符 `DrawNote` | 擦音符 | 同上 |
| 画音高 `DrawPitch` | 擦参数 | `CommonParamEditorView::setEraseMode(true)` 的等价路径 |
| 手绘橡皮 `ErasePitch` | 擦参数 | 同上 |
| 描摹音高 `TracePitch` | 擦参数 | 同上 |
| 音符分割 `SplitNote` | **不响应** | 整段笔画吞掉 |
| 锚点编辑 `EditPitchAnchor` | **不响应** | 整段笔画吞掉 |
| 调制音高 `ModulatePitch` | **不响应** | 整段笔画吞掉 |
| 区间选择 `IntervalSelect` | **不响应** | 整段笔画吞掉 |
| 参数编辑器 `Draw`/`Erase`/`Trace` | 擦参数 | `ParamEditorItem::beginPenEraserStroke()` |
| 参数编辑器 `Shape`/`Scale`/`Anchor` | **不响应** | 整段笔画吞掉 |
| 轨道编排区（两套后端） | **不响应** | 整段笔画吞掉 |

Legacy 侧接入点集中在 `PianoRollGraphicsView` 的 `applyToolPitchEditMode()`（它已经把工具翻译成 `setEraseMode`/`setTraceMode`/`setCurveTransformMode`），以及各 `PianoRollEditHandler` 子类的 `mousePressEvent`。RHI 侧在 `PianoRollRhiWidget` 的 `PitchEditType` 与 `beginPitchEdit()` 附近。

**"不响应"的实现在笔层完成（直接吞掉），不进入工具**——这样"不响应"的工具不需要各自加判断。"不响应"时的悬停表现见 5.7。

#### 7. 悬停期侧键与反端：光标反馈

5.1 末节已确认这条路径可用。这一条只驱动光标，不改任何笔画语义。

`EditorPenHoverWatcher` 分两份实现（决策 8）。Windows 那份沿用仓库里已有的写法（`EditorTouchProbe.cpp:134` 的 `NativeFilter` 是同一种东西，安装点在它旁边的 `EditorTouchProbe::install()`），要点：

- 用 `QCoreApplication::installNativeEventFilter()` 装一个进程级过滤器，**只读取，永远返回 false**——Qt 的 `QWindowsPointerHandler` 还要照常处理同一条消息（`MainWindow::nativeEvent()` 是另一个先例，但那是窗口级的，这里要的是全局状态）。
- 只处理 `WM_POINTERUPDATE/DOWN/UP`，先 `GetPointerType()` 确认 `PT_PEN` 再 `GetPointerPenInfo()`，只取 `penFlags` 的 `PEN_FLAG_BARREL` 与 `PEN_FLAG_INVERTED | PEN_FLAG_ERASER`。悬停期消息频率约 260 条/秒，所以按状态变化再做后续动作，不要在每条消息上改光标。
- 其他平台那份从悬停的 `QTabletEvent` 读 `buttons()` 与 `pointerType()`（6.5 的推断），按 6.7 标注为未验证。
- 状态与 Qt 的 `QTabletEvent` 各自独立，只需在**落入编辑器控件范围时**生效：悬停光标属于视图职责，由 `EditorPenController` 在悬停 move 之间维护，别让全局状态直接在任意控件上改光标。
- `EditorPenController` 只暴露平台无关的查询（`eraseHintFor()` / `eraseHintActive()` / `eraseHintRefused()`），原生类型不越过垫片边界。
- **只在这条状态上做两件事**：换光标、记下侧键最近按下的时刻。不要拿它的**边沿**去判断"用户开始了一个新动作"——菜单弹窗的 SetCapture 会让它来回抖（教训见 11-A）。

#### 8. 接管之后必须仍然成立的既有行为

接受 tablet 事件之后，被接管的那两类笔画不再产生 Qt 合成的鼠标事件，因此以下几处必须逐项确认（它们此前都靠笔的鼠标流工作）：

- 悬停提示与光标形状（决策 1 就是为它们保留的）
- 边缘自动滚动读的 `lastPointerPosition`（第四节）
- `EditorPointer::isPointerPressed()` 的安全网
- 触摸路径：`EditorTouchController` 的吞事件判据不受影响（5.1 结论 4），但需实测确认触摸长按菜单、双指导航、手势惯性均无变化

#### 9. 笔画的中断：系统打断=丢弃，离开放大量程=释放

一条被接管的笔画有两种非正常结束，语义刻意不同：

- **系统中断**（窗口失活、控件隐藏）：走 `EditorPenController::interrupt()`。**不合成任何 release**，改为调 `EditorPenTarget::abortPenEraseStroke()`——视图丢弃这笔擦除已暂存的全部内容并解除 `beginPenEraserStroke()` 的武装，进程级擦除意图与流计数归零。这和触摸被第二指打断（走 `cancelTouchPointerInteraction()`，丢弃）、ESC（Discard）是同一条语义：用户没有确认过的落库会让人惊讶。Legacy 侧武装（handler 换装、pitch/param 擦除模式）只有 `endPenEraserStroke()` 家族能还原，`discardAction()` 不负责还原，所以钩子实现为 `discardAction()`（丢弃）＋ `endPenEraseStroke()`（解除武装），两者均幂等。RHI 侧无 begin/end 武装，其调用点既有的 `abortPointerInteractions()` 覆盖同一职责。
- **笔离开放大量程**（结束帧没到 widget）：走 `EditorPenController::cancel()`，维持"补一次合成 release"的释放语义。笔画物理上已经结束，已发生的内容照常提交，与鼠标在窗口外松手一致；菜单照旧不弹。

在这次区分之前，失活/隐藏走的也是释放语义，后果是"被系统打断的删除悄悄落库"且与触摸取消不一致。Legacy 后端的 `TimeGraphicsView::event()` 在 `WindowDeactivate` 上对触摸层调 `cancel()`、对笔层调 `interrupt()`，与两个 RHI 调用点对齐。

### 5.5 侧键的第二条流：平台自己的右键

侧键在 Windows 上不只是 tablet 事件里的一个按键，它同时是**一条独立的传统鼠标流**。真机日志（`TouchProbe`）里，侧键每一次按下/抬起都会在原生消息层产生完整的一套：

```
win RBUTTONDOWN synthesized from touch
win RBUTTONUP   synthesized from touch
win CONTEXTMENU synthesized from touch
```

`QWindowsContext::handleContextMenuEvent()` 把这条 `WM_CONTEXTMENU` 原样转成 `QContextMenuEvent`，位置取 `msg.pt`，也就是**光标当前所在处**。钢笔层接受 tablet 事件挡不住它——它是另一条消息，跟 tablet 事件没有关系。于是：

- 侧键原地点击：平台的这条消息落到**我们自己的菜单弹窗**上，不会变成给编辑器的 `QContextMenuEvent`，因此看不出差别（真机日志里一次点击只出现一条 `context menu passed through`，就是我们自己发的那条）；
- 侧键拖动擦除：平台只在"点击"形态下发这套消息，拖动时没有，因此没事；
- **菜单被一次按下关掉之后**（见 5.6）：消息落到编辑器窗口上，变成一份新的菜单弹在抬笔处，说不通——这一条是判断二存在的理由。

因此 `EditorPenController` 吞掉 `reason() == QContextMenuEvent::Mouse` 的那条菜单事件（自己的菜单 `reason() == Other`，不会误伤）。判据有两条：

| 判据 | 覆盖的情形 |
| --- | --- |
| 被接管的侧键笔画已开始（`m_platformMenuPending`） | 正常路径。**必须在按下那一刻置位，不能在笔画结束时**——平台的消息是在**抬键**时产生的，结束再置位就等于在要吞的事件之后才武装 |
| 侧键刚按下过（`penBarrelActive()`，400 ms 内） | 那次按下被菜单弹窗吃掉了，本层根本没看到笔画，只剩"笔杆侧键刚按下过"这一条痕迹 |

两条都不会误伤手指长按转右键的那一份：前者要一条被接管的笔画，后者要求侧键在 400 ms 内按下过，而长按本身就要按住远超 400 ms。

### 5.6 菜单不能吃掉笔的笔画

侧键原地点击弹菜单之后，**菜单开着时再按住侧键拖动，擦不掉东西**：`QMenu` 是带鼠标抓取的弹出窗口，笔的按下被它拿去（按下本身是用来关掉菜单的），钢笔层一行事件都收不到，于是既没有擦除，也不会有任何提示；而平台那条右键流照旧在抬键时发一份，屏幕上就变成"什么都没发生，松手又在原地冒出一个菜单"。

真机日志长这样（钢笔层完全缺席，只有平台和自己两条菜单）：

```
21:42:06.420 win RBUTTONDOWN / RBUTTONUP / CONTEXTMENU     ← 平台自己的
21:42:06.436 EditorTouchController  context menu passed through
```

**现状按"真鼠标语义"接受：这一次按下属于菜单**（它把菜单关掉），因此擦除要从下一次开始；平台上那份多余菜单已由 5.5 的判据二吞掉，所以不会出现"松手又冒出一个菜单"。

**待优化**（"同一次拖动就擦掉"）：要做到它，这一次按下必须活下来；曾经的边沿触发方案因悬停垫片状态被捕获切换搅动而不可行，机制与后续方向见 11-A。

### 5.7 不响应时的悬停表现

工具不响应时，笔画被整段吞掉，工具根本收不到按下，但**悬停反馈仍然会画出来**：分割工具的红叉、锚点编辑的虚线插入预览，都只由 hover/move 事件驱动，跟"这个笔画能不能做这件事"无关。结果是屏幕上画着一个不可能发生的动作。

判据与笔画一致，只是把"这个笔画要不要吞"换成"要不要显示"：

| 钢笔层状态 | 悬停表现 |
| --- | --- |
| 反端/侧键在范围内，工具**能擦** | 橡皮光标（`EditorPenController::eraseCursor()`） |
| 反端/侧键在范围内，工具**不能擦** | `Qt::ForbiddenCursor`，并撤回本工具的悬停反馈 |
| 没有反端/侧键提示 | 各视图自己的光标与提示，照旧 |

撤回走 `PianoRollEditHandler::suppressHoverFeedback()`（分割工具清掉指示器，锚点工具清掉虚线预览且保留 `cursorInView`，笔一离开就能恢复）；两套后端的悬停/移动入口都先问 `EditorPenController::eraseHintRefused(tool)`，问到了就直接返回，不再把这次移动喂给工具。参数编辑器的锚点前景同样处理——它只服务锚点工具，因此任何擦除提示都意味着拒绝。

### 5.8 悬停期状态垫片

悬停期（笔在范围内、未接触）的侧键与反端状态在 Windows 上过不了 Qt（5.1 末节）。因此 `EditorPenHoverWatcher` 分两份实现：

| 实现 | 来源 | 状态 |
| --- | --- | --- |
| Windows | 进程级原生过滤器读 `WM_POINTERUPDATE/DOWN/UP`，`GetPointerType()` 确认 `PT_PEN` 后 `GetPointerPenInfo()` 取 `penFlags`。只读取，永远返回 false，Qt 的指针处理器照常处理同一条消息 | 真机验证 |
| 其他平台 | 悬停的 `QTabletEvent` 自带的 `buttons()` 与 `pointerType()`（X11 的 `tabletData->buttons` 由 XI 按键事件累积，macOS 的 `buttonMask` 同理） | 源码推断，未验证 |

垫片是进程级单例，因为悬停期按侧键**不产生任何 Qt 事件**，只能靠原生消息主动推送（`changed()` 信号）。它只在"悬停期 + 当前工具能擦"时把编辑器的光标换成橡皮（`EditorPenController::eraseHintFor()`），笔画语义不受影响；两处后端的光标逻辑都先问这一句，避免把橡皮光标改回工具光标。悬停提示的另外两态见 5.7。

`TabletLeaveProximity` 与 `WM_POINTERLEAVE` 都会把状态整体清零，`setState()` 又只在三元组真的变化时才发信号——**"清零再填回"因此会合成一次假的"侧键刚按下"**。垫片只负责如实发布状态，判断留给使用者，别在这条状态上做边沿触发。

## 六、可移植性（其他平台与其他笔）

### 6.1 天然可移植的部分

核心设计只用到 Qt 事件 API，没有任何 Windows 概念，因此换平台不需要重新设计：

| 设计元素 | 用到的 API | 可移植性 |
| --- | --- | --- |
| 笔画边界用接触状态 | `QTabletEvent::pressure()` | ✅ |
| 反端判据 | `QTabletEvent::pointerType() == Eraser` | ✅（反端来源各平台不同，见 6.3） |
| 侧键取得 | `QTabletEvent` 的 `buttons()` | ✅（按键值不跨平台，见 6.2） |
| 独占笔画 | `event->accept()` | ✅（源码依据见 6.4） |
| 拖动/点击区分 | 自行按位移判定 | ✅ |
| 逐工具策略表 | `EditorPenTarget` | ✅ |

### 6.2 需要改写的判据：侧键的按键值不跨平台

Windows 上笔的侧键上报为 `buttons().testFlag(Qt::RightButton)`，这个值**不能跨平台照抄**：

| 平台 | 笔尖 | 侧键 | 来源 |
| --- | --- | --- | --- |
| Windows | `Left` | `Right`，**独占**（替换掉 Left） | 实测 + `qwindowspointerhandler.cpp` |
| X11 | `Left` | 笔杆两个键分别是 X 键 2/3，映射为 `Middle` / `Right`，且**叠加**（`buttons \|= b`） | `qxcbconnection_xi2.cpp:1497-1507`，注释写明 `the tip, plus two barrel buttons` |
| macOS | `Left` | 由 `NSEvent buttonMask` 跟踪 | `qnsview_tablet.mm:77` |

两点结论：

- 判据应写成**"笔设备上的非左键即侧键"**，而不是写死 `RightButton`。Wacom 双键笔杆在 X11 上还能分出上下两颗键（`Middle`/`Right`），Windows 上不行（6.6）。
- 这让"**接触状态必须用 `pressure` 判断**"这条从"Windows 上的坑"升级为跨平台必需：X11 的 `buttons` 可能同时含 `Left` 和侧键。

### 6.3 反端的来源各平台不同，但都能得到 `Eraser`

| 平台 | 反端如何产生 `PointerType::Eraser` |
| --- | --- |
| Windows | `PEN_FLAG_INVERTED \| PEN_FLAG_ERASER`，且是**惰性注册的第二个 `QInputDevice`**（实测） |
| X11 | Wacom 驱动上报的工具 id 列表（`Intuos* Airbrush Eraser`、`Art Pen Eraser` 等，`qxcbconnection_xi2.cpp:150-185`），并靠 `WacomSerialIDs` 上报 proximity |
| macOS | `NSPointingDeviceTypeEraser`（`qnsview_tablet.mm:165`） |

`pointerType()` 这层判据可以统一写；要留意 Windows 上反端设备首次接触才注册，所以**"反端设备存在"不能当能力探测**。

### 6.4 "接受 tablet 事件即接管鼠标流"是跨平台的

这条机制的依据是 Qt 自己的合成开关，各平台后端都会把它关掉：`windows`、`wayland`、`cocoa`、`ios`、`android`、`wasm` 无条件设 `setPlatformSynthesizesMouse(false)`，`xcb` 则在 XInput2 事件选择成功后设置（`qxcbconnection_xi2.cpp:94`，失败时不设）。所以"接受事件 → Qt 不再合成鼠标"在主流桌面平台都成立；X11 那个条件分支意味着**没有 XInput2 的异常环境**需要另测。

### 6.5 悬停期状态：接口一套，实现两份

按决策 8，垫片不是 Windows 专用类，而是"接口 + 两份实现"（见 5.8）：

| 实现 | 悬停期侧键与反端的来源 | 状态 |
| --- | --- | --- |
| Windows | 原生 `WM_POINTER` + `GetPointerPenInfo()` 的 `penFlags`（Qt 在这一层把它丢弃了） | ✅ 真机验证 |
| 其他平台 | **大概率不需要原生代码**：X11 的 `tabletData->buttons` 由 XI 按键事件累积、与接触状态无关（`qxcbconnection_xi2.cpp:1497-1507`），macOS 的 `buttonMask` 同理（`qnsview_tablet.mm:77`），悬停期的 tablet 事件本身就该带着侧键状态，直接从 `QTabletEvent` 读即可 | ⚠️ 源码推断，未验证 |

这个分工让接口很薄：`EditorPenHoverWatcher` 只需回答"悬停期侧键是否按下、是否反端"。Windows 走原生消息，其他平台走 tablet 事件，都读不到的极端情况退化为没有光标反馈，笔画语义不受影响。

### 6.6 其他笔（Wacom 等）在 Windows 上

Windows 上所有笔统一走 WM_POINTER（Windows Ink），映射一致，所以不做任何设备特判。三个边界要知道：

- **Wacom 驱动里关掉"使用 Windows Ink"之后，笔会退化成普通鼠标**（不再产生 `QTabletEvent`），钢笔层整个不介入，行为回到今天：反端在画、侧键是右键。这是本设计覆盖不到的场景，也不是编辑器能修的，只能靠文档告知用户开启 Windows Ink。
- **双键笔杆在 Windows 上被 Qt 合并成一个 barrel 标志**（`PEN_FLAG_BARREL`），分不出上下键；X11 反而能分出两颗（6.2）。若要区分，垫片读的原始 `pointerFlags` 里有 `POINTER_FLAG_SECONDBUTTON` 可用，但手头没有这类笔可验，列为将来。
- 笔压、倾角、旋转各平台都上报（`QTabletEvent`），但本设计明确不用（第七节）。

### 6.7 其他平台分支的落地方式与核对清单

按决策 8，macOS/Linux 的判据与垫片实现同期写入，但**没有任何真机验证**，因此带三条约束：

- 代码里在推断得来的分支上写明依据（哪个文件哪一行）并注明未验证，便于首次上真机时快速定位。
- 文档**不宣称支持这些平台**，只写"已按各平台后端写法接入，待验证"。
- 首次在目标平台真机上跑时按下面四个问题逐条核对，很可能需要微调——最可能出问题的是 X11 侧键的**叠加**语义（`buttons` 同时含 `Left` 与侧键）与反端依赖的 Wacom 工具 id 列表：

1. 接受 `QTabletEvent` 后，该平台是否真的不再给出派生的鼠标事件（6.4 的条件分支是否成立）？
2. 侧键在接触期上报成哪个/哪些 Qt 按键，是否与 `Left` 叠加（6.2）？
3. 反端是否稳定给出 `PointerType::Eraser`（6.3）？
4. 悬停期侧键与反端能否从 `QTabletEvent` 直接读到（能则 6.5 的第二份实现成立）？

## 七、明确不做

- **不处理笔的长按与系统圆环**。笔尖按住 6.9 秒都不产生 `QContextMenuEvent`（5.1 结论 5），功能上无需处理；圆环动画在 Qt 侧无 API 可关，不做窗口过程级拦截。
- **不引入笔压与倾角**。平台已上报 `Pressure`/`XTilt`/`YTilt`，但编辑器目前没有任何按压敏感的表达方式，不在本次范围（第十二节已记为已知限制）。
- **不动触摸任何行为**，包括触摸长按转右键。
- **不为笔加设置开关**。触摸那套手势开关是为了"关掉退回 Qt 默认合成"，笔没有等价的退回目标——反端与侧键在退回后是错的，没有用户会想关掉。

## 八、测试

两个测试目标都不需要硬件，把可判定的部分做成单测：

- `src/tests/TestTouchGestures/` 覆盖 `EditorTouchGesture` 的全部判定：分流规则、点按与双击、长按两种走向、第二指中止、双指平移不漏缩放、逐点更新不产生伪捏合、两轴锁定与锁定保持、惯性速度估计、三指抬一指的导航交接、丢状态后的触点收养。
- `src/tests/TestPenInput/` 覆盖 `EditorPenStroke` 与两张策略表：分流规则（哪类输入才接管）、笔画边界由接触状态给出（含抬笔那一帧压力为 0 不误判为悬停、以及抬笔被报成 move 的情形）、中途的侧键假 press/release 既不改语义也不结束笔画、侧键锁定后中途松键不改变本笔画、反端与"侧键+拖动"合成为带擦除意图的左键笔画、侧键 slop 两侧的走向（补发按下 vs 要菜单）、不支持擦除的工具整段吞掉且不会退化成菜单、取消只释放不弹菜单、系统中断（`aborted()`）不产生任何意图且随后笔画照常起笔，以及两张策略表的每一条映射。

指令：`ctest -R "TestTouchGestures|TestPenInput"`，或直接跑 `build/Debug/out/bin/` 下的同名可执行文件。

悬停垫片走 Windows 原生消息，没有单测可写，只能真机验，手段见第九节（`TouchProbe` 与平板上的人工手势序列）。

## 九、探针

两层各有一个探针，回答两个不同的问题：**平台送来了什么**（`TouchProbe`，独立窗口）与**我们怎么处理的**（应用内，开发者开关）。

### 9.1 TouchProbe（平台侧）

`src/tools/TouchProbe/` 是一个独立诊断窗口，桌面应用本身回答不了这两个问题：

1. 触摸是以 `QTouchEvent` 到达 Qt，还是只有合成鼠标
2. 触控笔产生 `QTabletEvent`、鼠标事件，还是两份都有

探针只观察指针、滚轮和原生手势，不注册任何视口。

轨迹按设备着色，鼠标蓝、触摸绿、笔红、滚轮与原生手势黄。触摸的每个触点 id 取绿色系里的一个固定色调，彼此可区分又不会被误认成别的设备。**合成鼠标画成灰色虚线**，意外的合成一眼可见。

轨迹按笔画分段：触点抬起、鼠标或笔松开都会结束当前笔画，另外超过 300 毫秒没有新点也会断开（悬停、滚轮和原生手势没有明确的结束事件）。否则抬手后在别处再落下会被一条直线连起来。

HUD 显示最近事件与当前触点数，全量日志写到 `AppDataLocation/touch-probe.log`。

按键：`C` 清屏，`S` 切换吞掉合成鼠标（用与编辑器完全相同的判据），`A` 切换接受 tablet 事件（笔的接管开关，与 `EditorPenController` 的接受策略同源），`G` 切换 `SetGestureConfig`（对 WM_POINTER 窗口无效的那条路），`Q` 切换按压手势查询的应答（`EditorSystemGestureSuppressor` 用的那条路，见第三节），`F` 全屏，`Esc` 退出。开关 `S` 可以直接看出吞与不吞的差别，被吞的事件在日志里标 `SWALLOWED`，轨迹上不再出现灰色虚线；开关 `A` 是它的笔版本——接受时该笔画不再出现派生鼠标事件，取而代之是密集的 tablet 事件。

探针也记录 `QContextMenuEvent` 及其 reason，用来确认长按是否引发了平台的右键模拟。

#### raw 行与两个系统手势开关

原始消息流带两个独立的系统手势开关与接触时长，用于复现长按行为的对照实验。

`G` 对探针窗口的 HWND 调 `SetGestureConfig(hwnd, 0, 1, {dwID=0, dwWant=0, dwBlock=GC_ALLGESTURES}, sizeof)`，`Q` 让原生过滤器应答 `WM_TABLET_QUERYSYSTEMGESTURESTATUS` 返回 `TABLET_DISABLE_PRESSANDHOLD`（不应答时留给 `DefWindowProc`）。两个开关可以任意组合。

每条原始消息都带当时的开关状态，所以日志自己说明它属于哪一组实验，开关中途被翻转也不会读错：

```
[G=on Q=off] raw      WM_TABLET_QUERYSYSTEMGESTURESTATUS -> 0, left to DefWindowProc
[G=on Q=off] raw      WM_RBUTTONDOWN extra=0xff515789 from=touch lastPointer=PT_TOUCH
[G=on Q=off] api      SetGestureConfig(hwnd=0x130130, dwBlock=GC_ALLGESTURES) touchWindow=1 touchFlags=0x0 -> TRUE
hold     contact lasted 1169 ms
```

- `raw` 行覆盖 `WM_POINTERDOWN/UP`（带指针类型，也就是 Qt 会缓存到它自己 `m_pointerType` 里的那个值）、`WM_GESTURE`、按压手势查询、以及 `WM_LBUTTON*/WM_RBUTTON*/WM_CONTEXTMENU`，后三类附带 `GetMessageExtraInfo()` 的签名来源（`touch` / `pen` / `none`）。
- `api` 行记 `SetGestureConfig` 的返回值、`GetLastError`、`IsTouchWindow` 与 `touchFlags`，随后读一次 `GetGestureConfig`。把"调用被接受"和"调用没起作用"分开。
- `hold` 行在每次触摸结束时给出这次接触的时长，用来看住按是否够到系统约 1 秒的阈值。

产物按部署目标选配置：本地调试用 `build/Debug/out/bin/`，上平板要走设备同一套发行版 Qt（`build/PortableDmlRelease/out/bin/`，RelWithDebInfo），再把 exe 覆盖到设备 `C:/Data/Lite/bin/TouchProbe.exe` 并用 `editor-session.ps1 -Action Start -EditorExe TouchProbe.exe` 在交互会话里启动，日志在设备 `%APPDATA%\TouchProbe\touch-probe.log`。

#### penraw 行

探针里另装了一个原生过滤器（`PenRawStateFilter`），在 Qt 之前读 `WM_POINTERUPDATE/DOWN/UP`，对 `PT_PEN` 指针调 `GetPointerPenInfo()`，把 Qt 拿不到的悬停期状态直接打出来：

```
penraw   WM_POINTERUPDATE barrel=on inverted=off inContact=off pos=(1813,1206)
```

只报状态变化（悬停消息约 260 条/秒，逐条打会把日志冲垮），首次观察必定报一次，因此笔尖悬停就能证明过滤器活着。这一行是 5.8 那个垫片的唯一验证手段：`barrel=on inContact=off`（悬停期按住侧键）与 `inverted=on inContact=off`（反端悬停）都无法从任何 `QTabletEvent`、`QMouseEvent` 或 `QInputDevice` 上读到。

构建目标 `TouchProbe`，产物在 `build/Debug/out/bin/`。

### 9.2 应用内探针

开发者设置页的 **Log touch events** 打开后，两个控制器都会写日志；行首 tag 取自源文件名，所以日志窗口按 `EditorTouchController` / `EditorPenController` 过滤即可。开关默认关闭，写的是 Debug 级别。

#### EditorTouchController

每个触摸事件一行：

```
touch update [0:hold(412,233) 1:move(688,240)] nav->nav tracked=2 out=[NavUpdate]
touch update [0:move(400,233) 1:move(700,240)] nav->settling tracked=2 out=[NavEnd,NavBegin,NavUpdate]
```

字段依次是事件类型、每个触点的 id 与状态与坐标、手势阶段的前后变化、状态机当前跟踪的触点数、这一轮吐出的意图。触点被收养时行尾会多一段 `adopted=[1]`。另外几种不在触摸事件里发生、但足以解释卡死的时刻也各占一行：`TouchCancel`、被吞掉或被放行的上下文菜单、被吞掉的合成鼠标按下与抬起、控件主动 `cancel()`。

#### EditorPenController

回答每个笔画走了哪条路：

```
pen tip press Pen pressure=0.17 -> Qt                  笔尖交回 Qt
pen sidebutton press buttons=2 pressure=0.48 -> taken over   侧键被接管
pen eraser press buttons=1 pressure=0.46 -> swallowed        反端被吞（工具不响应）
pen Begin at (467,143) erase                            派生笔画开始
pen Move at (479,143) erase                             派生笔画移动
pen End at (888,140) erase                              派生笔画结束
pen ContextMenu at (638,82)                             原地点击要菜单
pen ignored mid-stroke release (buttons=2)              笔画中途的 press/release 噪声
pen swallowed platform context menu at (712,190)        吞掉平台给侧键补的那份菜单
```

三处读法要留意：

- `ignored mid-stroke` 的 `release` 是**印错的标签**：这一支同时覆盖"笔画中途的假 press/release"和"侧键还没越过 slop 的移动"（两者都不产出意图），而标签只看 `TabletPress` 之外一律写 `release`。因此侧键刚落下时那一串 `ignored … (buttons=2)` 实际是**移动**，越不越过 slop 要看后面有没有 `pen Begin`。
- `pen Move` 是逐点写的，一笔下来能有几百行，排查时按 `Begin/End/ContextMenu/press` 过滤。
- **Idle 阶段的 tablet move/release 一行都不打**（`phase() == Idle` 时既不产出意图也不进噪声分支）。所以"日志里钢笔层一行都没有"本身就是"事件根本没到我们这里"的证据，而不是"到了但没处理"。

## 十、设置项

触摸、触摸板与笔没有全局开关，始终开启；`DirectManipulation` 的两个开关（多点触控手势、精密触控板与滚轮滚动）已随 DirectManipulation 一并删除，旧配置文件里残留的键会被忽略，下次保存时消失。

**唯一的触摸相关设置**是通用页「笔和触控」卡片里的**用手指绘制参数**（`general.drawParamWithFinger`，默认关），语义见第三节「手指只做导航」。它只改单指落在参数面板与钢琴卷帘音高工具上的归属：双指导航、笔、鼠标、音符类工具与区间选择全都不受影响，因此读它是每手势一次的直读（`appOptions->general()->drawParamWithFinger`），不设缓存——进行中的手势保持起手时锁定的模式，下一次手势生效。

离散滚轮的平滑与否仍由外观设置里的动画开关决定。笔没有开关（决策 7）。

## 十一、待优化项（触控笔）

### A. 菜单开着时按侧键只关菜单、不擦除（现状，已被接受）

侧键点击弹出菜单之后，不关菜单直接在菜单外按住侧键拖动：不擦除，松手也不再冒第二份菜单（平台那份已由 5.5 判据二吞掉）。机制：`QMenu` 带鼠标抓取，笔的按下被弹窗拿去关自己，钢笔层一行事件都收不到。这与真鼠标"在菜单外按一下关掉菜单"的语义一致。

若要"同一次拖动就擦掉"，这一次按下必须活下来，而触发时机不能用悬停垫片的状态边沿——菜单的 SetCapture 会让 `WM_POINTERLEAVE` → 垫片 `clear()` 归零 → 重新填回，合成出假的"侧键刚按下"。**教训：不要用持续状态量的瞬时变化判断"用户开始了新动作"，这个量会被捕获切换和进出范围搅动。** 可行方向：垫片补报 `inContact` 并加探针行；只在"新接触开始"（此前连续 ≥120 ms 非接触）时同步解除弹窗捕获（`releaseMouse()`，只是平台侧 `ReleaseCapture()`，不会展开 `exec()` 的嵌套循环）、再用排队的 `close()` 关菜单，让 tablet 按下落到编辑器（需真机确认消息目标窗口）；兜底是允许钢笔层接受一个它没看到按下的笔画。改动面大，有明确需求前不做。

### B. 反端受同一机制影响

菜单开着时反端同样擦不掉（按下被弹窗吃掉）。解决 A 时必须用"接触开始"而非"在范围内"触发——反端悬停期"在范围内"是常态，否则就是 A 里那个误关菜单的翻版。

### C. 轨道编排区没有禁止光标

`EditorPenPolicy::arrangement()` 恒为"不响应"，但 `TracksRhiWidget` 仍显示它自己的悬停光标。是否改成"橡皮在这里什么都不能做"的禁止光标，等钢琴卷帘的效果定下来再一起拍。

### D. 非 Windows 分支未验证

垫片的第二份实现、侧键的按键值、反端的 `Eraser` 判定都只来自源码推断，见第六节，首次上机时按 6.7 的四个问题逐条核对。

## 十二、已知限制

- 触摸键盘的自动弹出策略属系统设置，应用侧不介入；内联编辑器在键盘引发的窗口 resize 下必须存活的契约见第十七节。
- 触控笔笔尖在编辑器里仍是"平台合成鼠标"的老路径，压感与倾角没有被利用（反端与侧键走钢笔层，会自己合成鼠标事件）。
- 侧键原地点击在"不支持擦除"的工具下仍然要一份上下文菜单：要菜单与这个工具能不能擦无关，只有擦除受策略表约束。若实测发现这与工具语义冲突，需要重新拍板。
- 悬停期的橡皮光标在"当前工具不能擦"时不出现，改成禁止光标，并且该工具的悬停反馈（分割红叉、锚点虚线）同时撤回。光标与提示都不该承诺一个笔画做不到的事。
- 轨道编排区（`EditorPenPolicy::arrangement()` 恒为不响应）目前**没有**接禁止光标，见 11-C。
- 侧键那条平台右键流只在"点击"形态下出现（拖动态实测没有）；如果将来遇到平台的右键在拖动中途就冒出来的机型，`penBarrelActive()` 那条判据仍然覆盖得到，不需要改。
- **菜单开着时按侧键只关菜单、不擦除**，反端同理，见 11-A。这是被接受的现状，不是回归。
- 悬停垫片的非 Windows 实现来自源码推断，未在 X11/macOS 真机上验证，见 11-D。
- 笔尖的长按圆环与触摸的长按方块是同一个系统开关，垫片只在窗口属于编辑器时才应答。**对话框或文本字段里的长按**仍然会看到系统圆环与系统菜单，见第三节。这是有意的范围收窄，不是遗漏。
- 触屏手指没有悬停状态。钢琴键盘、标尺和音素区域的悬停提示由指针悬停事件触发。
- 外部文件拖入轨道时，边缘滚动读取系统指针位置。使用触屏拖入文件时，投放指示依赖平台同步接触点与指针位置。
- 触控板路径由 `EditorWheelController` 处理（不再使用 Direct Manipulation，见第一节与 `input-device-routing-design.md`），触控板用户需回归确认平滑滚动、捏合与松手惯性正常。
- 双指以上（三指及更多）不识别，多余的手指会被忽略直到全部抬起。
- 触摸长按菜单由应用自己拥有（判定 450 毫秒、抬手时弹出），系统那套方块与约 1 秒阈值已关闭，见第三节。

## 十三、对话框与列表的触摸滚动

选项页、搜索和各业务列表由 Qt Quick 的 `Flickable`、`ListView` 或 `TableView` 处理触摸。内容超出视口时，单指拖动滚动，快速扫动松手后可以继续滑行。采用 `Flickable.StopAtBounds` 的视图在内容边缘停止。列表项在轻点时才选中，起拖后由滚动容器取得该触点。

### 排序把手

- 设置里的包扫描路径和自动化访问根目录共用 `SettingsPathList`。轻点行体选中，拖动行体滚动列表或外层设置页。左侧把手接收鼠标和触摸拖动，拖动时显示目标位置，松手后保存顺序。系统取消和 Esc 会撤回排序，下一次仍可从把手起拖。
- 填写歌词的分割与标注规则由行体点选、左侧把手重排。拖到列表边缘可以继续滚动，取消手势会丢弃顺序预览。说话人混音列表用各行左侧把手调整来源顺序。
- 轨道头左侧的序号区域接收重排手势。预览与插入位置随指针更新，拖至边缘时自动滚动。把手之外拖动列表时，垂直位置与编排画布同步。系统中断会撤回此次重排。

### 调值与试听

混音台的轨道通道可横向滚动，母线固定在右侧。轨道背景和推子轨道的空白处可起手滚动，增益推子从滑块起拖，声像条可从任意位置起拖。笔尖或手指按下时保持原值，沿调节方向拖动时按相对落点的位移调值。音频引擎即时预览，松手提交一次工程修改。系统取消、控件隐藏或窗口分离时，未提交的预览恢复到工程值。

用鼠标或笔尖双击增益滑块可恢复到 0 dB，双击声像条可恢复到中央。手指也可在增益推子的轨道上双点恢复。连续两次拖动调值仍是两次独立的调整。

音频设置的增益和声像滑块在拖动中即时试听，松手后保存。MIDI 设置页的琴键接收从键面开始的单指滑奏，拖过不同键时更新试听音符。系统取消会释放仍按住的琴键。

## 十四、下拉列表的触摸选择

下拉弹层用 Qt Quick `ListView` 显示选项。用笔尖或手指拖动列表时，经过的条目不会改变滚动位置。允许越界滚动的列表在松手后回弹，保留已有选择和弹层。轻点条目后才应用选择并关闭。Esc 关闭弹层并保留原值。键盘或鼠标同样可以浏览并选择条目。

## 十五、钢琴卷帘内联歌词编辑器的触摸转发

### 问题

双击可打开内联歌词编辑器（`InlineTextEditOverlay`），但手指点击文本框或长按会让编辑器退出。根因：触摸被画布触摸控制器认领并 accept 后 Qt 不再合成鼠标，控制器的合成鼠标直接 `sendEvent` 给画布、绕过子控件解析，lineEdit 永远收不到输入。

### 三种"自接管"形态的实测失败

编辑器试图自己接管落在身上的触摸流，三种形态全部失败（本机触摸屏 + `developer.logTouchEvents` 探针逐层取证）：

1. 事件过滤器装在"最近一个接受触摸的祖先"（legacy=viewport、RHI=RhiWidget）上认领；
2. 应用级过滤器认领；
3. 子控件自开 `WA_AcceptTouchEvents` 并在自身 `event()` 认领。

三者共同症状：TouchBegin 能收到并认领，之后整条流的 TouchUpdate/TouchEnd **只投到窗口层、从不下发到任何 widget**（`translateRawTouchEvent` 因点级 target 为空整体丢弃）——长按定时器永远等不到结束。用私有头实测点级 target 证实：认领后 target 始终为 null。

关键机制：**Qt 的隐式触摸抓取（`QApplication::notify` TouchBegin 分支 → `activateImplicitTouchGrab` 写点级 target）只在"投递接收者自身 event() 认领"时持久化**——画布（`EditorTouchController` 在 `PianoRollRhiWidget::event()` / `viewportEvent` 里认领）的流 target 落盘、update/end 全程可达；同一认领挪到过滤器或子控件 event() 均不落盘。`QEventPoint` 用 `QExplicitlySharedDataPointer`、setter 不 detach、`QMutableEventPoint::update` 明确保留 grabbers——丢弃点在投递链更深处，源码静态推演无法解释，以实测为准（Qt 6.11.2）。

### 契约（画布持有流 + 转发）

既然只有画布认领可靠，编辑器不再自接管，改为**画布持有流、原样转发**：

- `EditorTouchTarget` 新增四个带默认实现的虚函数（默认 no-op，只有钢琴卷帘两个后端覆写）：`touchRelayTextBegin/Move/End/Cancel`，坐标为控制器投递坐标（legacy=viewport 本地、RHI=widget 本地），Begin 返回是否接管。
- `EditorTouchController` 在手势机逐点分派 `Pressed` **之前**询问：落在激活编辑器上的点立即转发并脱离手势机（不进 pressed/moved/released、不计入 `syncActivePoints`）——接管先于 tap/drag/long-press 分类，静止按住也能立即进入编辑。
- 覆盖层公开 `relayTouchBegin/Move/End/Cancel(globalPos)`，把转发流重放为发给 line edit 的鼠标事件：点按定位光标、拖动选择。
- **长按菜单归属松手**：覆盖层内 450 ms / 12 px 漂移阈值的定时器只置 pending，观察到 TouchEnd 才 post `QContextMenuEvent`（走 line edit 的 `CustomContextMenu`）——与画布长按菜单同一时序；流被平台吞掉则优雅退化为不弹。
- **自愈**：新 Begin 遇到上一条未收到 End 的流，先补发 release 再接管。
- 平台取消（TouchCancel、窗口失活、控件隐藏）经控制器 `cancel()` 走 `touchRelayTextCancel`。
- 点按编辑器外的画布照常走画布手势，其合成鼠标 press 触发覆盖层既有的"点击外部提交"；转发期间的第二根手指仍归手势机（导航/点击外部语义不变）。
- 覆盖层的全部提交路径（Enter/Esc/FocusOut/外部事件）不变；`InlineEditLabel`（轨道名/剪辑名等）经同一接口自动受益。

### 真机回归（触摸）

双击打开；快速单击定位光标无菜单；按住 0.6 s / 2 s 松手瞬间弹编辑菜单；按住后拖动选择无菜单；点编辑器外提交退出；长按画布音符菜单照旧；鼠标与笔行为不变。

## 十六、拖拽浮层定位

音素时长和说话人混合比例使用独立的 Qt Quick 提示窗口。鼠标、触摸和触控笔共用定位规则，卡片优先显示在接触点正上方并水平居中。工具栏的鼠标悬停提示跟随控件的原生窗口，音符歌词提示以音符矩形上缘为锚点。

- `ToolTip::pointerClearance()` 通过屏幕的 `physicalDotsPerInch()` 把 10 mm 换算成逻辑像素。屏幕缺少有效物理尺寸时按 96 DPI 计算，且净空至少为 24 个逻辑像素。歌词提示和其他矩形锚点共用相同的放置逻辑，净空为 4 个逻辑像素。
- 提示窗口优先选用调用方提供的屏幕，其次选锚点所在的屏幕，最后回到主屏。上方空间不足时优先翻到下方，最终位置限制在屏幕可用范围内。
- `PhonemeItem` 和 `SpeakerMixEditorView` 使用输入事件中的屏幕坐标。说话人混合读数在两次输入之间使用最近一次收到的位置。连续读数关闭淡入，更新位置时保留窗口当前的可见性和透明度。

`TestGuiComponents` 覆盖净空、屏幕钳制、翻转、内容改宽后的重新居中，以及在弹出菜单出现时关闭悬停卡片。真机可通过拖动音素边界、拖动混合分割线和使用触控笔悬停，检查实际接触点与读数的相对位置。

## 十七、内联编辑器与 Windows 触摸键盘

### 问题

触摸双击音符打开歌词编辑器后，触摸键盘弹出的瞬间编辑器退出、键盘随之缩回，触摸下无法就地输入。本机取证显示弹出键盘**全程没有失活事件**、应用始终在前台，失活因此不是成因。

### 根因（事件日志取证）

给 `InlineTextEditOverlay::eventFilter` 装临时全事件打点，复现一击命中：

```
Resize on QWidgetWindow
Resize on MainWindow
SUBMIT
```

Windows 弹出触摸键盘时会把前台窗口 **resize 出键盘空间**（本系统对所有应用如此，且不派发失活），overlay 过滤器把"祖先 `Resize`"当作外部事件提交了编辑。紧随的 `FocusOut(reason=1)` 是关闭的结果，不是原因。

### 契约

- 祖先 `Move`/`Resize` 不再提交编辑：窗口 resize 时 Qt 保持滚动值不变，锚点仍在编辑器下面，不需要重新锚定。键盘引发的 resize 存活；用户主动的滚动/缩放仍经 Wheel 与视图侧信号（scale/visibleRect/size）关闭。
- 失活类路径同样放行（`WindowDeactivate`、`ApplicationDeactivate`、reason 为 `ActiveWindowFocusReason` 的 FocusOut）：Win10 的 TabTip 确实会夺激活，这段防御对那类设备生效；语义与 item view 编辑器一致。
- 保留的外部关闭路径：点击其他控件（MouseButtonPress）、Wheel、宿主 Hide/换父、`WindowStateChange`（最小化）、Esc/Enter、目标删除。
- **`InlineEditLabel` 同契约**：轨道名（TrackControlView）、剪辑工具栏、混音器增益/声像数值的编辑宿主。其 overlayParent 事件过滤器与自身 `resizeEvent` 原本"祖先 Move/Resize 即提交"，混音器真机上触摸双击进编辑后编辑框被键盘弹窗的 resize 秒关（表现即"无法进入编辑"），两处一并移除；保留的外部关闭路径（Wheel、宿主 Hide/换父、`WindowStateChange`、Esc/Enter、点击外部）不变，resize 后锚点可能陈旧为同款取舍。

### 真机回归（触摸）

双击进编辑；键盘弹出后编辑器存活；窗口被压缩后编辑器仍贴在音符上；键盘输入可达；回车提交与点击外部收尾正常。桌面鼠标行为不变之外有一处有意取舍：Alt-Tab 与点击其他应用时编辑器保持打开，回到应用内任意一按即提交——与 item view 编辑器一致。
