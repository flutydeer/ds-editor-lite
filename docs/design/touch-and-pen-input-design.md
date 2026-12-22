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

手指手势由编辑器决定是否弹出菜单。对平台随后合成的重复菜单事件单独去重，详见第三节。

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

各画布实现 `EditorTouchTarget` 和 `EditorPenTarget`，在 Qt Quick 的事件入口将输入交给控制器，处理后再决定是否继续传递。

| 入口 | 触摸策略 | 触控笔策略 |
| --- | --- | --- |
| `PianoRollCanvasItem::routePointerInput()` | 音符选择状态和当前工具决定拖动含义 | `PianoRollScene` 提供当前工具的橡皮行为 |
| `TrackCanvasItem::routePointerInput()` | 通过 `TrackClipLayer` 命中剪辑，空白处平移 | 编排区不执行笔擦除 |
| `ParamEditorCanvas::event()` | 由当前 `ParamEditorTarget` 决定单指能否编辑 | `ParamCurveEditor` 按工具选择擦除策略，`SpeakerMixEditorView` 不执行笔擦除 |

画布在所属窗口变化时更新事件监听。窗口失活、画布隐藏或输入被阻止时需要中断正在进行的操作。

### 触摸：手势状态机

`EditorTouchGesture` 只接收触点 id、控件坐标和毫秒时间戳，返回一串意图。它识别：

- 点按与双击
- 超出 tap slop 的拖动
- 超时未移动的长按
- 双指导航（平移加两轴捏合）

关键的时序约定：**导航更新必须每个触摸事件 flush 一次**。`moved()` 在双指阶段只记录位置，真正的平移量和缩放系数由 `flushNavigation()` 产出。如果按触点逐个计算，两指同向平移时先动的那根手指会让跨距先缩后涨，表现为一次可见的缩放抖动。

### 触摸：合成鼠标事件

单指编辑不改动任何既有交互状态机，而是翻译成 `QMouseEvent` 发给控件。事件携带原始触摸设备指针，因此代码可以通过 `EditorPointer::isTouchDevice()` 反查来源。

触摸和笔控制器把合成事件发给对应的画布项，事件位置使用画布本地坐标。内联文本的触摸转发见第十五节。

## 三、触摸手势定义

### 单指

| 场景 | 钢琴卷帘 | 轨道编排区 | 参数编辑器 |
| --- | --- | --- | --- |
| 点按对象 | 选中 | 选中 | 工具驱动 |
| 点按空白 | 取消选择 | 取消选择 | 工具驱动 |
| 双击 | 与鼠标双击一致 | 与鼠标双击一致 | 工具驱动 |
| 拖动已选中的对象 | 移动 | 移动 | 工具驱动 |
| 拖动已选中对象的边缘 | 改长度（音符上另有把手框，见下） | 伸缩（剪辑上另有同款把手框，见下） | 工具驱动 |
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

`EditorHandleGeometry` 提供把手环的公共几何、可见性、命中与绘制规则。`NoteHandleGeometry` 和 `ClipHandleGeometry` 只负责把各自的绘制矩形与圆角适配到这套公共规则。

**只在触摸下画。** 鼠标与笔的悬停光标已经说明了同一件事，多一层常驻装饰只会妨碍阅读。这需要一个新的进程级状态——`EditorPointerUtils` 里的**触摸编辑提示态**（`touchAffordanceActive()` / `latchTouchAffordance()` / `clearTouchAffordance()`）：

| 时机 | 动作 |
| --- | --- |
| `EditorTouchController::sendSyntheticMouse()` 发出合成按下 | 置位。发出**之前**置位，所以这一次按下引起的选中变化就已经带着环 |
| 同层收到非触摸设备的鼠标事件（`swallowForeignMouseEvent`） | 清除 |
| 同层收到 `HoverMove`、`HoverEnter` 或 `HoverLeave` | 清除提示并保留悬停事件供画布和笔控制器处理 |

手指合成按下时才显示把手。长按弹出上下文菜单不会产生合成按下。鼠标、触控板或笔接管后清除把手，画布在可见性变化时请求刷新。

`NoteHandleGeometry::frameVisible()` 要求恰好选中一个音符，当前工具为选择、区间选择或画音符，且目标音符没有打开内联歌词编辑器。

**命中优先级是环带在前，音符本体在后（提示态下）。** 环带是画出来的抓手：相邻音符一旦压住环带，本体扫描总会先命中未选中的邻居，排在后面的环带兜底就永远轮不到，抓手会退化成平移画布。因此压在环带上的邻居让位，改由环带之外的本体部分选中——代价是邻居被环带盖住的那 16 像素选不中，手指得落在它自己的本体上。环带只在提示态为真时参与命中，所以鼠标与笔的命中结果与加环之前逐点相同。

`PianoRollNoteEditor` 提供选中音符和把手可见性，`PianoRollRenderer` 在帧中绘制把手。`PianoRollCanvasItem::touchContentAt()` 优先检查左右抓取区域。

### 轨道剪辑缩放的把手框（触摸专有）

轨道编排区的剪辑在触摸选中后显示与音符同款的把手环。洞的四边压在剪辑的可见绘制边界上，**整圈环带位于剪辑之外**。左右竖带较厚并带握把指示线，是手指抓的把手。上下横带只负责闭合，保持较薄以免压到相邻行。中间露出的剪辑本体和标题保持完整。

伸到剪辑外面的竖带会压到相邻或同轨重叠的剪辑。命中时先检查选中剪辑的左右竖带，再走原本的剪辑命中顺序。压在竖带上的邻居因此让位，由带把手的选中剪辑拿到这次拖动。`TrackClipGesture` 在把手可见时用同一套几何判定左、右边缘与向外扩张的抓握区，旧有的鼠标和触控笔容差判定保持不变。

窄剪辑的触摸容差可能覆盖整个剪辑，命中时先按左右竖带判定，避免右手柄被左手柄的命中区间抢占。上下横带不参与命中。绘制和音符共用 `EditorHandleGeometry`，主题色走独立的 `editor.clipHandle.*` token。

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

- `ParamCurveEditor` 依据设置决定单指编辑策略。`SpeakerMixEditorView` 保留单指调节混合比例的行为。
- 钢琴卷帘只覆盖五个音高工具，音符类工具（画音符、擦音符、切割）与区间选择**一律不变**——它们存在的意义就是被拖拽；
- 笔与鼠标不走这条链路，任何情况下都照旧使用当前工具。

轻点"什么也不做"是刻意取舍，而不是漏改：曲线与音高锚点都没有"先点选再拖动"这一类需求，轻点直通交互层就只是一次落点或锚点编辑，正是这个开关要拦下的行为。

实现上有两点不能想当然：

1. **只改 `touchBlankDragAction()` 挡不住全部路径。** `EditorTouchController::onSingleBegin()` 里"轻点"与"长按"两条路本来就绕过它（`tap` 一律直通交互层，见上一节），而钢琴卷帘在显式工具下 `touchContentAt()` 对任何落在音符上的位置都返回 `Selected`，同样会绕过它。所以新增了更强的判据 `EditorTouchTarget::touchFingerEdits()`（默认 `true`），只有它返回 `false` 才把整条单指流降级为导航。
2. `EditorTouchTarget::fingerStreamFor()` 根据编辑开关、轻点、长按、命中和空白处拖动策略选择 `Consumed`、`Pan`、`DeferredPan`、`Synthetic` 或 `DeferredSynthetic`。两种开关状态共用同一个决策表。

**参数面板的水平分量要转发给钢琴卷帘。** 参数面板的水平位置本来就归钢琴卷帘所有（第 2 节：`PianoRollEditorView` 把 `scaleX` 与 `horizontalBarValue` 同步给参数面板，Shift+滚轮也转发给钢琴卷帘）。手指平移若只写参数面板自己的滚动条，曲线会与上方音符错位，因此水平分量经 `horizontalPanRequested(double)` 交给钢琴卷帘执行、参数面板再跟随；转发的是**增量**而不是值，否则参数面板较小的滚动范围会把钢琴卷帘的可滚动范围夹小。垂直分量仍由参数面板自己处理（该方向本来没有滚动余量）。钢琴卷帘自身的平移不需要转发，它持有这条时间轴的水平位置。

钢琴卷帘优先识别选中音符的把手，再按音符和工具决策。轨道编排区优先识别选中剪辑的把手竖带，再查询当前剪辑的选中状态。参数面板将内容命中报告为 `None`，由当前编辑目标确定单指拖动策略。

### 双指

双指在任何状态下都是导航，两轴独立：

- 平移跟随两指质心
- 横向捏合缩放时间轴，纵向捏合缩放键高或行高
- 缩放锚点是质心，不是鼠标光标位置

**主导轴锁定**：一次双指手势内只允许一个方向缩放，除非两个方向的幅度接近。判定用累计对数缩放量，`|ln fx|` 超过阈值且超过 `|ln fy|` 的 `axisLockRatio` 倍时锁定横向，反之锁定纵向，两者接近时两轴同时放开。锁定在手势结束前不再改变，避免后半程手指走偏就开始缩放另一个轴。

判定发生的那一帧会用累计对数量补齐（`exp(ln 累计)`），锁定前积累的位移不会被丢掉。

**第二指落下会中止正在进行的单指操作。** `cancelTouchPointerInteraction()` 调用各画布的取消路径，清理拖动和预览，避免提交半截编辑。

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

**长按判定和菜单弹出分开处理。** 在对象上静止 450 毫秒后，`EditorTouchController` 记下按下位置并停止该触点的对象拖动。最后一根手指抬起后才弹出菜单，以免菜单接管尚未结束的手势，误选触点下方的命令。中途切换为多指导航或取消手势会撤销待弹出的菜单。

`EditorPointer::postContextMenu()` 用 `QCoreApplication::postEvent()` 将上下文菜单事件投递给画布。它将画布局部位置转换为场景坐标和全局坐标，让嵌套的 Qt Quick 项在当前触摸事件派发结束后按原位置打开菜单。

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

**命中容差**。音符和剪辑边缘通过 `EditorPointer::resizeTolerance()` 取得命中容差。触摸流活跃时容差为 `AppGlobal::resizeTolerance` 的 2.5 倍。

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

笔和触摸的接入范围见第二节。平台测量来自 Windows 真机，macOS 和 Linux 的笔输入仍需设备验证，见第六节。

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
| 合成事件目标 | 对应的 Qt Quick 画布项 | 和普通画布输入共用本地坐标与编辑操作 |
| 触摸路径 | **一行不改** | 笔与触摸的设备、`source` 标记、接受策略三者都不相交 |

### 5.3 分层与接入点

`EditorPenController` 将笔事件交给 `EditorPenStroke` 跟踪接触状态，并依据 `EditorPenTarget` 提供的策略分发笔画。接入点见第二节。

### 5.4 设计细则

按输入分成的八条，前七条是行为契约，第八条是它们对既有行为的约束。

#### 1. 骨架与接入

画布将笔事件交给 `EditorPenController`。控制器判定是否接管本次笔画，将接管的输入转换成编辑器操作，并处理操作结束后可能到达的重复平台事件。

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

当 `pointerType` 为 `Eraser` 时，控制器设置擦除意图并合成左键笔画。各工具按第 6 条的策略执行。右键在参数、音符和菜单中的用途不同，不能统一表示擦除。

#### 5. 侧键：拖动擦除 / 点击菜单

落笔时若锁定为侧键按下，**先不合成任何按下**，只记位置与时刻：

- 位移超过阈值 → 在该笔画**原始起点**补发一次左键按下并置位擦除意图，随后照常转发移动（起点不能取越过阈值的那一点，否则擦除会从偏后的位置开始）。整段不再触碰右键，因此应用自己不会弹菜单。
- 一直未超过阈值就抬起 → 确认是侧键点击，改为合成一次右键 press/release，走既有的上下文菜单路径。

阈值取与触摸长按同一个 slop 常量，避免两套手势手感不一致。

**平台自己还有一条右键流**，接受 tablet 事件挡不住它，见 5.5。

#### 6. 各工具的橡皮策略

`EditorPenTarget::penEraserAction()` 依据当前编辑工具给出橡皮操作。

| 区域和工具 | 橡皮操作 |
| --- | --- |
| 钢琴卷帘的 `Select`、`EraseNote`、`DrawNote` | 由 `PianoRollNoteEditor` 擦除音符 |
| 钢琴卷帘的 `DrawPitch`、`ErasePitch`、`TracePitch` | 由 `PianoRollPitchEditor` 擦除音高 |
| 参数曲线的 `Draw`、`Erase`、`Trace` | 由 `ParamCurveEditor` 擦除参数 |
| `SplitNote`、`EditPitchAnchor`、`ModulatePitch`、`IntervalSelect` | 不响应 |
| 参数曲线的 `Shape`、`Scale`、`Anchor` | 不响应 |
| 轨道编排区、说话人混合 | 不响应 |

不支持擦除时，笔控制器消费这段橡皮笔画，避免误触当前工具。悬停表现见 5.7。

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

- **系统中断**。窗口失活或控件隐藏时，`EditorPenController::interrupt()` 通过 `EditorPenTarget::abortPenEraseStroke()` 放弃未完成的擦除。此时合成释放会误提交中间结果。
- **笔离开感应范围**。结束帧没有送到画布时，`EditorPenController::cancel()` 补齐释放事件，结束笔画。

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

菜单打开时，点击菜单外部的第一笔用于关闭弹层，编辑器没有收到这次按下。此时仍需过滤系统在抬笔时补发的右键菜单事件。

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

`PianoRollController` 在更新光标时先查询 `EditorPenController::eraseHintFor()` 和 `eraseHintRefused()`，防止工具自身的悬停光标覆盖笔的提示。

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

`TestEditorInteraction` 在无硬件环境下验证手势与笔画规则。

- `tst_touch_gestures.cpp` 覆盖点按、长按、第二指中断、逐点更新时的缩放、轴锁定、惯性和多指交接。
- `tst_pen_stroke.cpp` 覆盖接触边界、侧键状态锁定、点击和拖动的区分、擦除策略、取消及中断后的新笔画。

原生悬停状态需要 Windows 指针消息和支持悬停的设备。设备验证方法见第九节。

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

菜单打开时，在外部按下侧键并拖动会关闭菜单。下一笔才能擦除。平台补发的菜单按 5.5 去重。

原生菜单捕获变化可能引发 `WM_POINTERLEAVE`，使悬停状态暂时清空后恢复。不能仅按侧键状态的瞬时变化推断用户开始了新的接触。

### B. 反端受同一机制影响

菜单开着时反端同样擦不掉（按下被弹窗吃掉）。解决 A 时必须用"接触开始"而非"在范围内"触发——反端悬停期"在范围内"是常态，否则就是 A 里那个误关菜单的翻版。

### C. 轨道编排区没有禁止光标

`EditorPenPolicy::arrangement()` 不提供擦除操作，`TrackCanvasItem` 保留编排区自己的悬停光标。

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

## 十五、内联文本编辑的触摸输入

钢琴卷帘的歌词和轨道上的剪辑标题共用 `QuickInlineTextEdit`。输入框可直接接收触摸，画布取得触点时也可通过 `EditorTouchTarget` 转交给正在编辑的文本框。

- 控制器在分类轻点、拖动和长按之前调用 `touchRelayTextBegin()`。被文本框接管的触点继续走 `touchRelayTextMove()`、`touchRelayTextEnd()` 或 `touchRelayTextCancel()`。
- 画布将本地坐标换算为全局坐标。文本框把按下和移动转换为定位光标与拖选文字的输入。
- `QuickInlineTextEdit` 使用系统的 `mousePressAndHoldInterval()` 和 `startDragDistance()` 判断长按。滑动超出拖动阈值会取消菜单，保持长按到松手时才弹出编辑菜单。
- 新触点开始、触摸取消或编辑结束时清理上一条触摸流，防止文本框保留按下状态。

真机验证要分别检查轻点定位、拖选、长按松手弹菜单、点外部提交和画布本身的长按行为。

## 十六、拖拽浮层定位

音素时长和说话人混合比例使用独立的 Qt Quick 提示窗口。鼠标、触摸和触控笔共用定位规则，卡片优先显示在接触点正上方并水平居中。工具栏的鼠标悬停提示跟随控件的原生窗口，音符歌词提示以音符矩形上缘为锚点。

- `ToolTip::pointerClearance()` 通过屏幕的 `physicalDotsPerInch()` 把 10 mm 换算成逻辑像素。屏幕缺少有效物理尺寸时按 96 DPI 计算，且净空至少为 24 个逻辑像素。歌词提示和其他矩形锚点共用相同的放置逻辑，净空为 4 个逻辑像素。
- 提示窗口优先选用调用方提供的屏幕，其次选锚点所在的屏幕，最后回到主屏。上方空间不足时优先翻到下方，最终位置限制在屏幕可用范围内。
- `PhonemeItem` 和 `SpeakerMixEditorView` 使用输入事件中的屏幕坐标。说话人混合读数在两次输入之间使用最近一次收到的位置。连续读数关闭淡入，更新位置时保留窗口当前的可见性和透明度。

`TestGuiComponents` 覆盖净空、屏幕钳制、翻转、内容改宽后的重新居中，以及在弹出菜单出现时关闭悬停卡片。真机可通过拖动音素边界、拖动混合分割线和使用触控笔悬停，检查实际接触点与读数的相对位置。

## 十七、内联编辑器与 Windows 触摸键盘

Windows 触摸键盘出现时可能压缩前台窗口的可用空间。现场记录中，主窗口收到尺寸变化时应用仍处于前台。窗口尺寸变化本身不应提交编辑。

内联编辑的焦点、提交和取消由[内联文本编辑契约](inline-text-edit-overlay-design.md)规定。真机验证时双击打开歌词编辑器，打开触摸键盘并输入文字，检查编辑框仍贴合目标音符、回车提交生效、点击外部能正常结束编辑。
