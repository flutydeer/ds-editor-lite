# 时间轨与标题栏时间码

## 时间（秒）轨

轨道编辑器和钢琴卷帘都可以在标尺正下方显示一条 28 个逻辑像素高的时间轨，与小节、拍和 tick 对照。它位于曲速和拍号信息行之前。整分钟、整秒和亚秒的刻度从行底向上依次变短，标签靠左上方。
- 这一行**不叠小节/拍网格**，只画自己的秒刻度。刻度按缩放与所在曲速区间自适应，从 `100ms` 逐级放宽到 `1h`（见「刻度算法」）。步长 ≥ 1s 的区段省略十分位（`0:15`），否则带十分位（`0:02.5`）。分段选档加上区间边界处跳标已保证相邻标签不会重叠，因此标签**不做 elide**：靠视口边缘时由绘制裁切掉超出部分，标签本身仍是完整的。
- **默认隐藏**，两个窗口各管各的，和曲速轨、拍号轨一致：
  - 轨道窗：列表头「轨道显示」菜单第一项「时间（秒）轨」（`actionTimeLane`，排第一是为了和行内顺序一致）只切换本窗口，不写设置；
  - 钢琴卷帘：「设置 → 外观 → 钢琴卷帘 → 显示时间（秒）轨」写入 `AppearanceOption::showTimeLane`（默认 `false`），热生效；
  - 钢琴卷帘没有激活片段时强制隐藏（与曲速轨、拍号轨一致）。
- 纯展示：**不做吸附、不做 seek、不产生命中态**，双击与右键在这一行无动作。滚动/缩放只经既有滚轮信号转发给画布，不改画布网格。
- 与曲速轨、拍号轨一样，这一行同样接收 `setTimeRange` 同步、绘制播放头实线与上一位虚线，并转发滚轮（Ctrl 横缩、Alt 纵缩、Shift 横滚、无修饰纵滚）。
- `InfoLaneItem::applyTheme()` 读取标尺刻度和文字的语义色。

### 标题栏时间码弹层

- 将鼠标移到标题栏时间码上，单击下方出现的向下箭头可立即展开弹层。双击读数可直接编辑，右键可开合弹层。
- `TimecodePopup` 加载 `TransportTimecode.qml`。弹层左侧显示小节、拍与 tick，右侧显示分钟、秒与毫秒。下方可以切换音乐位置、经过时间或同时显示两种格式。
- 两个输入框描述同一个位置。回车或结束编辑时，`submitPosition()` 将合法输入换算成 tick 并移动播放头。非法输入恢复当前值。
- 播放头移动时，输入框通过绑定跟随当前位置。正在修改的字段暂时保留用户草稿，提交后恢复绑定。
- 「显示模式」直接决定标题栏时间码自己的格式，热生效并持久化到 `AppearanceOption::timecodeFormat`（默认 `barBeatTick`，即现状）。三种格式：
  - `barBeatTick`：`001:01:240`（`Timeline::getBarBeatTickTime`）
  - `time`：`01:14.514`（完整时间码，与改动前一致）
  - `both`：`001:01:240 · 01:14.514`
- 位置编辑不是文档变更：不写文档、不产生 Undo、不改 `documentVersion`，只可能改设置 JSON。

## 格式契约

秒轨标签最多保留一位小数，分钟不补前导零。标题栏与弹层的经过时间显示到毫秒。解析器接受最多三位小数。

固定格式走 C Locale（`docs/guides/localization.md` 的例外条款），单位换算全部落在 `MusicBase`：

| 接口 | 行为 |
|----|----|
| `MusicTimeConverter::formatSecondsLabel(ms, includeTenths = true)` | 标尺秒轨用的**简洁**写法：`%lld:%02lld.%lld`，即 `0:02.6`；先四舍五入到十分位再分解秒与分（`59.96s` → `1:00.0`，`359.9994s` → `6:00.0`）；`includeTenths = false` 时输出 `%lld:%02lld`（`1:14`），同样先取整到十分位再截去小数，因此 `74.514s` 不会变成 `1:15`；负数与 `NaN` 钳到 `0:00.0`；分钟不补零、不设上限 |
| `MusicTimeConverter::formatTimecode(ms)` | 标题栏时间码用的**完整**写法：`%02lld:%02lld.%03lld`，即 `01:14.514`；四舍五入到整毫秒后分解（`59.9996s` → `01:00.000`）；负数与 `NaN` 钳到 `00:00.000`；分钟补到两位、超过 99 自然变 3 位 |
| `MusicTimeConverter::parseMinSec(QStringView, double *ms)` | 两种写法共用一个解析器：接受 `mm:ss.mmm` / `m:ss.d` / `m:ss` / `ss.d`；小数 1~3 位按毫秒右补齐（`.6` → 600，`.614` → 614）；秒可大于 59（`0:75.0`）；归一化全角冒号；空串、负数、超长小数、多个冒号一律 `false` 且不写输出参数 |
| `TimecodeFormatUtils::formatPosition(timeline, tick, format)` | 三种显示格式的唯一生成处，负 tick 钳 0 |
| `TimecodeFormatUtils::parsePosition(timeline, text, format, *tick)` | 三种格式的唯一解析处；`both` 取 `·` 之前那半段，含 `.` 的输入按秒坐标解析，否则按小节:拍:tick |
| tick 反解 | `qRound(timeline.msToTick(ms))`，结果 `<0` 或超 int 范围判为非法 |

`both` 的渲染与剥离共用同一个分隔符（`TimecodeFormatUtils` 内部的 `combinedSeparator()`），标题栏与弹层不会各写一套。

秒轨的简写会损失不足十分之一秒的精度。需要显示和输入毫秒时使用完整时间码。

## 信息轨绘制

`InfoLaneItem` 的 `Kind::Seconds` 分支调用 `paintSeconds()` 绘制秒刻度，曲速与拍号分支使用 `paintChips()`。各信息行共用时间范围、播放头和滚轮转发。时间单位由 `MusicTimeConverter` 处理，标题栏和弹层由 `TimecodeFormatUtils` 统一格式化和解析。

## 刻度算法

- 候选步长（ms）：`100/200/500/1000/2000/5000/10000/15000/30000/60000/120000/300000/600000/900000/1800000/3600000`，后一档整除前一档，缩放时只增删线不重排。
- 选档：**每个曲速区间各自选档**，按该区间自己的像素密度取 `step * 像素每毫秒 >= 64` 的最小档，超出则取最粗档。像素每毫秒 = `(width / tickSpan) * bpm * ticksPerQuarterNote / 60000`。一个区间内 ms 到像素是线性的，所以区间内相邻标签的间距恒等于 `step * 像素每毫秒`。整条轴共用一档时，快慢悬殊的窗口只能迁就最慢的那一段，快速段的标签会稀到几百像素一个（`TestApplicationGui::timeAxisLaneDividesEachTempoSegmentAtItsOwnStep` 固定这一条）。
- 定位：可见 tick 窗口先经 `timeline.tickToMs` 求 ms 区间，每个刻度再 `timeline.msToTick` 回到 tick、经 `tickToX` 落到像素——**变速点自动正确**，刻度永远落在该秒值真实对应的位置，而不是按平均速度线性铺。
- 区间边界：相邻两段的档位不同时，后一段的第一个刻度可能落在前一个标签后半格的位置（例如前段步长 1s、后段 0.5s、边界在整 0.5s 处，两者只隔 500ms）。此时保留刻度线、只跳过标签，下一格照常标，所以任意相邻两个标签的间距都不小于 64px（比较留 0.5px 余量，吸收浮点误差与恰好等于下限的档位）。标签形状随之分段：步长 ≥ 1s 的区段不带十分位，否则带。
- 上限：单行最多 2000 个刻度（防御性边界，正常缩放远达不到）。

## 显隐

- 轨道窗的秒轨是**本窗口状态**：`actionTimeLane` 直接切换轨道与其左侧标题的可见性，不写选项，与曲速轨、拍号轨完全一致。
- 钢琴卷帘的秒轨读**外观选项** `AppearanceOption::showTimeLane`（默认 `false`），在 `updateInfoLanesVisibility()` 里与另两条轨一起处理，`anyLaneVisible` 也把它算进去，底部那条分隔线随三条轨一起显隐。
- 两边互不影响：在轨道窗勾选秒轨不改变钢琴卷帘的设置，反之亦然。

## 标题栏读数的展开与编辑

时间码、曲速和拍号共用 `TransportReadout`。鼠标悬停时，读数下方会出现与字段同宽的展开区，移向箭头时保持显示。单击箭头后展开区收起，弹层紧贴原读数框的下沿打开。任一读数弹层打开期间，悬停在同一播放栏的三个读数上都不会显示展开区。单击读数本身不会展开弹层。展开区隐藏后不占用时间轴的点击区域。

双击读数或在字段获得焦点后按 Enter、F2 可内联编辑。右键和 Alt+↓ 可直接开合弹层。触屏和笔输入保留轻点展开、双击编辑，轻点后等待系统的双击间隔以区分这两种操作。

`PopupInlineEditLabel` 在展开时调用 `preparePopup()` 准备最新值，并把原读数框左下角的全局坐标传给 `presentPopup()`。点击同一字段关闭弹层时，只消耗本次按下事件。

## 主题

秒轨的主次标签使用 `editor.playhead` 和 `timeline.ruler.beatScale`。刻度颜色来自 `timeline.ruler.barTick`、`timeline.ruler.beatTick` 和 `timeline.ruler.subdivisionTo`。时间码弹层复用 `PopupSurface` 和 `ThemedTextField`，字号和控件高度由 `UiMetrics` 提供。

## 测试

| 覆盖 | 用例 |
|----|----|
| 格式与解析 | `TestMusicTime::musicTimelineMinSecFormatting`（标尺简洁写法与时间码完整写法、进位、>99 分钟、负数/NaN、无十分位写法、两种写法的往返精度、变速 Timeline 往返） |
| 选项存取 | `TestPreferences::appearanceTimecodeFormatAndTimeLane`（默认值、三值往返、未知值回落、非 bool 忽略） |
| 标题栏输入 | `TestApplicationGui::transportHoverArrowsOpenPopupsImmediately`、`transportReadoutsSupportKeyboardAndTouch`（悬停展开区、立即开合、键盘和触屏操作） |
| 时间码弹层 | `TestApplicationGui::timePopupEditsPositionAndDisplayFormat`（两框一致、秒值改位置、非法输入回滚、播放头跟随、模式切换落盘、内联编辑两种格式、文档不变） |
| 轨道窗显隐与顺序 | `TestApplicationGui::trackHeaderLaneMenuTogglesBothLanes`（三个菜单项、秒轨排第一、默认隐藏、勾选只切换本窗口且不动钢琴卷帘选项、取消隐藏） |
| 变速下的刻度密度 | `TestApplicationGui::timeAxisLaneStepKeepsLabelsApartAcrossTempos`（区间边界落在非整格位置时，相邻标签仍不小于 64px，只跳掉当格标签） |
| 分段选档 | `TestApplicationGui::timeAxisLaneDividesEachTempoSegmentAtItsOwnStep`（快速段用更细的档位、慢速段用更粗的档位，两段间距都不小于 64px，且快速段不满半空） |
| 设置页 | `TestApplicationGui::appearanceInputsPersistAcrossReopening`（新开关存在且落盘） |
| 钢琴卷帘三轨 | `TestNativeDesktop::pianoNavigationInputsReachTheActiveViewport`（三轨都可见、滚轮都转发给画布） |
| 设置自动化 | `TestApplicationServices::appearanceSettings`（新字段往返、越界枚举 `InvalidArgument`） |

## 明确不做

- 标尺本身不切成秒显示，也不提供「标尺右键切换」。
- 不按秒吸附，秒轨上点击/双击不 seek。
- 「显示模式」只作用于标题栏时间码，不改曲速对话框头部等其他位置的时间显示。
- 秒轨没有除菜单项以外的显隐状态，不记忆「每窗口各自打开」。
- 不碰 DSPX 序列化与文档状态，位置编辑不产生 Undo。
