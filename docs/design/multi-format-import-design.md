# 文档工作流与多格式导入 — 设计文档

> 状态：✅ 实施完成（2026-08-08）
> 本文由 docs/plans/document-workflow-and-multi-format-import-plan.md 整理而来；分阶段实施记录与提交清单已移除。

DSPX 异步读取、Package metadata 等前置工作的历史背景见
[异步工程加载 — 设计文档](async-project-loading-design.md)。

## 背景与目标

DS Editor Lite 的 GUI 文档请求由外层状态机处理保存保护和交互，MCP / JSON-RPC 使用显式参数与任务。
两者共享格式 Session、文档提交和提交后的收尾；在此之上接入 DSPX Import 与经 LibreSVIP 桥接的外部歌声工程格式
（SVP、USTX、VSQX、VSPX 等）。

整个设计分为两层：

```mermaid
flowchart TD
    UI["菜单 / 最近工程 / 拖放 / 启动参数"] --> Outer["DocumentWorkflowController\n外层文档状态机"]
    API["MCP / JSON-RPC"] --> Adapter["PublicAutomationHostAdapter\n无交互任务"]
    Outer --> Session["IProjectLoadSession\n格式内部加载会话"]
    Adapter --> Session
    Outer --> Committer
    Adapter --> Committer
    Session --> Prepared["PreparedProject\nReplace / Append payload"]
    Prepared --> Committer["DocumentAutomationFacade\n共享提交"]
    Committer --> Model["AppModel / History / 文档身份"]
    Committer --> Completed["afterCommit\n最近工程 / 默认目录 / 标题 / 活动片段"]

    Session -. "扩展" .-> Registry["ProjectFormatRegistry"]
    Registry -.-> Wizard["配置页 / 轨道选择"]
```

- GUI 外层状态机负责保存保护、并发拒绝和终止交互，自动化入口负责显式策略与任务受理。
- 内层 Session 负责格式解析、格式专用配置、进度、取消和错误报告。
- 外层只接收 `ready / failed / canceled` 和 `PreparedProject`，不理解 MIDI 通道、编码或歌手映射。
- Session 和 Converter 不得修改当前文档、历史、路径或最近工程。
- 当前文档只能由统一提交器替换或追加。

## 总体架构

### 外层状态机（DocumentWorkflowController）

使用 Qt `QStateMachine`：`Idle`、`ValidatingRequest`、`AwaitingSaveDecision`、`AwaitingSavePath`、
`Saving`、`StartingLoadSession`、`RunningLoadSession`、`Committing`、`AwaitingSessionCancellation`
（代码 `m_cancelingSessionState`）、`Failed`。

公开请求：`requestNew` / `requestOpen(path)` / `requestImport(path)` / `requestSave` / `requestSaveAs` /
`requestTermination(mode)` / `cancelCurrentOperation`。

当前规则：

- New、Open、Exit、Restart 在文档 Dirty 时进入保存保护；Import 不进入（追加编辑）。
- 普通请求在非 Idle 状态被拒绝并显示 busy 提示；Exit / Restart 在 Session 运行时先取消 Session。
- `Committing` 不允许取消。
- Session 回调同时校验当前 Session 对象和 `requestId`，过期结果不得提交。
- 保存路径取消、保存保护取消、Session 取消都回到 Idle，当前文档保持不变。
- `m_skipSaveGuard`：用户选择 Discard 或保存后 resume 时跳过重复的保存保护询问。
- 完成事件：`validationCompleted` / `saveDecisionCompleted` / `savePathSelectionCompleted` /
  `saveCompleted`，另有 `sessionStarted` / `sessionReadyEvent` / `sessionFailedEvent` /
  `sessionCanceledEvent` / `cancelSessionRequested` / `commitFinished` / `failureHandled` /
  `operationFailed` / `busyChanged` / `documentIdentityChanged` / `recentProjectFilesChanged` /
  `terminationApproved`。守卫必须保持纯读取（不得在 guard 中弹窗、保存文件、创建 Session 或修改模型）。
- 信号 `busyChanged` / `documentIdentityChanged` / `recentProjectFilesChanged` /
  `terminationApproved`。

### Session 协议（2026-08-08 冻结）

```cpp
class IProjectLoadSession : public QObject {
    Q_OBJECT
public:
    virtual void start() = 0;
    virtual void cancel() = 0;
    virtual PreparedProject takeResult() = 0;
    virtual quint64 requestId() const = 0;
signals:
    void progressChanged(const ProjectLoadProgress &progress);
    void ready();
    void failed(const ProjectOperationError &error);
    void canceled();
};
```

结果通过 `takeResult()` 移出，避免在 queued signal 中传递 move-only 所有权：

```cpp
using PreparedProject =
    std::variant<std::monostate, ReplaceProjectPayload, AppendProjectPayload>;
```

- `ReplaceProjectPayload`：完整 `ProjectModelData`、LoopSettings、来源路径、来源类型（Native / Foreign）、显示名。
- `AppendProjectPayload`：待追加的 ProjectModelData 和 tempo / time signature 导入选项。
- 后台 Task 只返回不含 QObject 的解析结果；QObject 模型在主线程物化。

### 统一提交

Replace 顺序：Session 物化完成 → Committing（禁用取消）→ 清理旧历史 → `AppModel::replaceProject()` →
设置 loop → 重置 Saved / Unsaved 历史基线 → 更新文档身份与路径并恢复 Active → 切换任务归属 →
`DocumentRuntimeServices::afterCommit`。
历史基线在 `modelChanged` 后再次建立（现有 UI 初始化可能产生模型 Action，避免误显示未保存圆点）。

`DocumentCommitInfo` 包含操作类型、前后身份、最终文档快照、原始来源路径和调用来源。
回调接收者可同步查询完整的新状态；失败、取消和预验证不会触发回调。异步打开在回调完成后才标记成功，
但工作流 busy 租约仍由原持有者释放。保存/另存为先完成文件写入，再更新路径与名称、设置保存点并通知，
因此保存点的观察者也能立即读到新的路径。

`AppContext` 统一更新最近 DSPX，并将完成信息交给 GUI 工作流控制器处理最后目录、标题和活动片段。
原始来源路径与加载临时副本、未保存文档的空身份路径分开传递。GUI 和自动化入口不再各自重复收尾；
派生的设置和界面命令保留 `InvocationSource` 与客户端身份，避免将无交互请求变成 GUI 请求。
Headless 不创建 GUI 控制器。GUI 在文档替换后激活首个歌声片段，空工程和纯音频工程清除旧活动片段；
保存不改变选择。标题从单次有效快照读取名称、路径和保存状态，替换中查询不可用时保留原显示。

文档身份规则：

- Open DSPX：保留路径、加入最近工程、应用文件 loop、标记 Saved。
- Open MIDI / LibreSVIP：路径为空、名称使用源文件名、loop 重置、标记 Unsaved、不加入最近工程。
- New：空路径、默认名称、默认 loop、标记 Saved。

Append 使用 `ImportProjectActions`（`ActionSequence` 子类）：
tempo / 拍号可选（TempoActions / TimeSignatureActions），所有 Track 插入属于同一历史记录，
一次 Undo / Redo 完整移除或恢复；文档身份保持不变；成功后激活第一个导入 Clip。

### 模型和历史所有权

```cpp
ProjectModelData AppModel::takeProjectData();
void AppModel::replaceProject(ProjectModelData &&data);
Track *AppModel::takeTrack(Track *track);
Track *AppModel::takeTrackAt(qsizetype index);
```

所有权规则：Track 在 AppModel 中由模型拥有；撤销/移除后由对应 Action 的 `std::unique_ptr` 拥有；
`RemoveTrackAction` 记录原始索引；History reset 释放 undo / redo 栈。

```cpp
enum class ResetState { Saved, Unsaved };
void HistoryManager::reset(ResetState state = ResetState::Saved);
```

无路径的外来工程即使 undo 栈为空也能正确显示 Unsaved；保存成功后 `setSavePoint()` 清除基线。

### UI 和终止流程

`MainWindow` 实现 `IDocumentWorkflowUi`，处理保存选择、另存为路径、扫描失败确认、错误和忙碌提示。`ensureProgressDialog()` 通过 `documentWorkflowOwner()` 取得对话框所属窗口。进度窗口允许取消，不能隐藏，进入提交阶段后禁用取消。

首次 `closeEvent` 忽略并提交 `requestTermination(Exit)`；批准后用 `QTimer::singleShot(0, ...)`
在下一轮事件循环重新关闭窗口，避免状态机转移中同步嵌套 `closeEvent`。

## 批量导入与拖放并行管线

与外层状态机**并行存在**（`DocumentImportController`，`src/app/Modules/Import/`）：

- 接收批量文件列表（多选 / 拖放），串行准备后由 `BatchImportActions` 直接提交并 `historyManager->record()`。
- **不经过外层状态机**：无保存保护、并发拒绝、requestId 校验；遵守追加语义。
- "菜单、最近工程、拖放和启动参数统一提交请求"只对**单文件入口**成立；批量 / 拖放走轻量管线。
- 当前仍为 MIDI 专用；未来新格式接入批量管线需 registry 化（遗留事项）。

## 格式注册与 Handler 契约（2026-08-08 冻结）

### ProjectFormatRegistry

单例（`projectFormatRegistry` 宏），构造时注册内置格式，`registerHandler()` 可追加：
`resolveByPath()` 按小写扩展名返回**第一个**匹配的 handler；`handlers()` 列出全部。

### IProjectFormatHandler

```cpp
struct ProjectFormatDescriptor {
    QString id;            // "midi" / "dspx" / "libresvip"
    QString displayName;
    QStringList extensions;
    bool canOpen = false;  // 文件 → 打开（Replace）
    bool canImport = false; // 文件 → 导入（Append）
    bool canExport = false;
};

class IProjectFormatHandler {
public:
    virtual ProjectFormatDescriptor descriptor() const = 0;
    virtual bool probe(const QByteArray &header) const = 0;  // 预留，当前按扩展名解析
    virtual IProjectLoadSession *createSession(const ProjectLoadRequest &request,
                                               IDocumentWorkflowUi *ui, QObject *parent) = 0;
    virtual ProjectImportConfigPage *createConfigPage(QObject *parent) = 0;
};
```

- `ProjectLoadRequest { filePath, purpose(Open|Import), requestId }`。
- `ui` 供交互会话使用（DSPX Open 的包降级确认框）；MIDI / LibreSVIP 忽略。
- 分派与白名单全部由 registry 派生：Open 校验 `canOpen`，Import 校验 `canImport`，无扩展名硬编码。
- 文件 → 打开对话框过滤器由 registry `canOpen` 动态生成。

### ProjectImportConfigPage

`ProjectImportConfigPage` 是 Qt Quick 表单使用的轨道列表模型。它提供轨道勾选、全选、选中数量、忙碌状态、速度和拍号选项。`ProjectImportConfigDialog` 负责确认、取消、主按钮状态和窗口高度协调。MIDI 配置页还维护编码和按通道解析，DSPX 配置页提供工程轨道选择。

### 导入配置对话框展示层

导入对话框由三层组成，格式差异只保留在页面模型和薄表单里：

1. **窗口外壳**：`QuickFormDialog` / `QuickFormPage` 统一标题栏、模态行为、底部命令栏、Esc/Enter 和表单区域定位。外壳在表单上方与底栏上方各预留 12 px，导入表单内部的上下留白因此只保留 4 px，与左右 16 px 一起构成四边一致的视觉边距。
2. **共享展示组件**：`ImportFormSurface` 提供单文件导入的版式骨架，`ImportTrackCard` 提供轨道选择列表，`ImportSettingsCard` / `ImportSettingRow` 提供设置分组和行，`ImportTimelineSettingsCard` 提供共用的“曲速、拍号”设置。组件只处理布局、主题和通用交互，不读取具体格式的解析字段。
3. **格式表单**：`MidiImportForm`、`DspxImportForm` 和 `MidiBatchImportForm` 只负责把对应页面模型接到共享组件上。DiffScope 工程文件与 LibreSVIP 工程文件共享 `DspxImportForm`，不各自维护界面。

单文件导入使用同一套响应式行为：左侧轨道卡片填满剩余高度，窗口拉高时列表随之扩展，窗口缩小时只缩短列表并启用滚动。轨道行分两种展示：MIDI 使用两行（名称、音域、音符数，加歌词预览），工程文件使用单行（名称、类型、音符数）。主按钮根据选中数量显示“导入 N 条轨道”，无选择时禁用并在底栏上方显示提示。进入忙碌状态时隐藏选中数量，只保留轨道区遮罩和命令栏状态。警告区占用列表让出的空间，并同步更新窗口最小高度，不依赖把整个窗口强制缩回初始高度。

右侧设置按作用分组。“读取与解析”影响从源文件读出的轨道、名称和结构，MIDI 的编码与分离通道放在这里。“写入工程”决定导入时携带哪些时间线元数据，曲速和拍号放在这里。将来 LibreSVIP 这类外部转换器按格式提供的读取参数，应作为新的设置卡片或行由对应格式表单组合进右列，而不是把通用导入框架改成字段枚举，也不需要复制布局和样式。转换器目前仍通过 stdio 使用默认选项，把这些参数接到 GUI 与转换进程是后续独立工作。

音频导出仍有自己的卡片组件，不在导入展示层范围内。

### UserInput DTO

```cpp
struct TextEncodingInput { QByteArray codec; };
struct TrackSelectionInput { QList<int> selectedTrackIndices; };
struct ChannelSeparationInput { bool separateChannels = true; };
struct TimelineOptionsInput { bool importTempo = false; bool importTimeSignature = false; };
struct MidiUserInput { TextEncodingInput encoding; TrackSelectionInput tracks;
                       ChannelSeparationInput channels; TimelineOptionsInput timeline; };
struct DspxUserInput { TrackSelectionInput tracks; TimelineOptionsInput timeline; };
```

配置页产出 DTO，Session 消费 DTO，Session 不直接读控件状态。`DspxUserInput` 同时被 LibreSVIP 复用
（已知命名瑕疵，冻结接受）。

### 冻结范围与审计结论

- 冻结：`IProjectFormatHandler` / `IProjectLoadSession` / `ProjectImportConfigPage` /
  `ProjectLoadTypes.h` / `ProjectFormatRegistry` / `UserInput.h`。
- 不冻结：Session / Task / Handler 实现类、配置页实现、对话框（内部实现可任意演进，
  如 libresvip 转换 task 的 C++ 移植）。
- 审计：接口经 3 类格式（MIDI / DSPX / LibreSVIP）× 2 种 purpose（Open / Import）验证，
  无已知待改点。
- **Issue API 剔除**：plan 曾设计 Warning / RecoverableError / FatalError 体系，代码零落地，
  无真实格式触发需求——不纳入冻结范围，等真实格式需求再设计。
- 冻结后接口变更需走 plan 评估。

## 格式会话

### ProjectLoadSessionBase（共享骨架）

`Controller/DocumentWorkflow/ProjectLoadSessionBase` 承载全部生命周期样板：
start / cancel / terminal 状态机、主解析任务管理（`createParseTask` / `handleParseResult` 钩子）、
可选重解析（`requestReprocess` + generationId 丢弃过期结果，`createReprocessTask` /
`handleReprocessResult` 钩子）、进度转发（`shouldPublishProgress`）、结果交接
（`finishWithResult` / `fail` / `emitCanceled`）。

- 会话子类只需实现钩子，净减约 370 行样板。
- MIDI 通道分离重解析是 `requestReprocess` 的第一个用户（generationId 语义见下）。
- 注意：`unique_ptr<opendspx::Model>` 前向声明成员要求显式析构在类型完整处定义
  （`OpendspxImportLoadSession` 的 `= default` 析构位于 .cpp）。

### MidiLoadSession

- Open 固定 Replace、Import 固定 Append；Open / Import 均弹配置页（`MidiConfigPage`）。
- 配置页内切换"分离 MIDI 通道" → `requestReprocess`：终止旧任务、generationId 递增，
  仅最新结果回写轨道列表并重新检测编码；过期结果丢弃，重解析失败保留上一个有效列表。
- 不发布进度（解析快，保持原行为）。

### DspxLoadSession（Open）

- 包等待：Package Ready 直接解析；Loading / Unknown 挂接 `moduleStatusChanged`；
  Error 时经 `IDocumentWorkflowUi::confirmOpenWithoutPackageMetadata` 确认降级。
- 物化用 `DspxProjectConverterUi`（NewProject 模式，loop 进 AppStatus）+ Replace payload。

### OpendspxImportLoadSession（DSPX 与桥接共享）

- `createParseTask` / `takeParsedModel` 为子类钩子；配置（`DspxConfigPage` 轨道选择）与物化共享。
- Import：基类 `DspxProjectConverter`（AppendToProject，loop 不触碰 AppStatus）+ Append payload。
- Open：`DspxProjectConverterUi`（NewProject）+ Replace payload（loop 进 AppStatus）。

## 桥接层：LibreSVIP

### 架构决策（stdio MVP，2026-08-08）

格式分两层——**原生层**（DSPX / MIDI，解析器编译进编辑器）+ **桥接层**（SVP / USTX / ACEP / VSQX 等）。

DiffScope 的对比方案：内部统一 `opendspx::Model`，原生只实现 dspx / midi，其余 30+ 格式全部通过
外部 libresvip 可执行程序转换（`rpc server` 模式，QtGrpc + protobuf，端口 15150，
`{inputIdentifier, outputIdentifier, inputData, options}`），输出 DSPX 二进制后由
`opendspx::Serializer::deserialize` 反序列化；格式清单只是元数据，真实能力来自 plugin catalog。

**决策：stdio 一次性调用（`libresvip-cli proj convert in out`）**。理由：

- 单向导入低频，libresvip 启动 5-6s（Python 打包）可接受；常驻进程收益小。
- 零新依赖（QProcess）；rpc 需 Qt 安装器加 QtGrpc 组件 + protobuf 工具链。
- 代价：格式选项无法 GUI 化（CLI 交互问答）、无转换警告展示、每次启动开销。

**远期方向**：将 libresvip（Python + mypyc）按需翻译为 C++ 库内嵌（先 SVP / USTX），
替换转换 task 内部实现，进程边界消失；Session / Handler 契约不变，仅 parse 实现替换。

### 转换链路

```
源文件（.ustx/.svp/...）
  → LibreSVIPConvertTask（QProcess：libresvip-cli proj convert <in> <临时.dspx>）
  → stdin 喂 40 行空应答（覆盖任意格式的交互问答，全部取默认值）
  → 输出 zstd 压缩 DSPX JSON（version 1.0.0）
  → DspxProjectParser::parse（opendspx::Serializer 自动检测 zstd 头并解压）
  → opendspx::Model → OpendspxImportLoadSession 配置 / 物化
```

要点：

- vcpkg opendspx（diffscope/opendspx 1ea5b75c，0.0.6#5）与 libresvip 2.8.1 输出兼容（探针实测）。
- 探针/消费者必须与库同 CRT：/MDd 探针链接 /MD release 库会垃圾值 + 崩溃（实测教训）。
- 超时：启动 10s / 转换 120s；失败取 stdout 尾部 200 字符作错误信息；临时文件转换后删除。

### 组件清单

| 文件 | 职责 |
| --- | --- |
| `Controller/Tasks/LibreSVIPConvertTask` | QProcess 转换 + 解析 |
| `Controller/DocumentWorkflow/LibreSVIPLoadSession` | 桥接会话（~30 行，两个钩子） |
| `Controller/DocumentWorkflow/OpendspxImportLoadSession` | 共享配置 / 物化基类 |
| `Modules/ProjectFormats/LibreSVIPFormatHandler` | 36 扩展名（排除 mid/midi/dspx 与泛 .xml）、canOpen / canImport、配置页复用 `DspxConfigPage`、可执行路径管理 |

### libresvip 部署与配置

- 获取：DiffScope catalog（catalogs.diffscope.org/3rdparty/libresvip/index.json）→ GitHub release
  （SoulMelody/LibreSVIP）v2.8.1 win-amd64（`LibreSVIP-CLI-2.8.1.win-amd64.zip`）。
- 在「设置 → 通用 → 模型」中填写 LibreSVIP 路径。解析器先读取保存的路径，再查找 PATH。
- 菜单入口：导入菜单「Project file (LibreSVIP)...」（扩展名从 registry 派生）。

## 已冻结决策

1. **配置页接口、生命周期及前后导航**：单页配置面板——Handler 提供 page widget，DTO 先行；
   多页向导容器后置（等真实格式暴露需求再评估）。
2. **配置变化引发重解析时哪些中间结果可复用**：解析产物（中间表示）跨配置复用；物化结果永不缓存；
   generationId 只丢弃过期物化。
3. **SingerMapping 粒度**（随 S5 暂缓）：按 track 建模 `{ sourceTrackId, targetSingerIdentifier,
   targetSpeakerId? }`，允许"未映射"状态；源 clip 显式指定不同歌手时才落 clip 级。
4. **歌手映射规则是否持久化**（随 S5 暂缓）：不持久化，每次导入重新映射。
5. **Import 时 tempo / time signature / loop 冲突统一表达**：复用 `importTempo` / `importTimeSignature`
   布尔选项；Import 永不触碰 loop，Open 整体替换。
6. **无法识别的参数、自动化曲线和资源降级**：分层降级——可安全丢弃 → Warning + 丢弃；
   影响正确性 → Warning + 保留；资源 → 走现有资源检查链。解析器永不因未知数据失败。
7. **RecoverableError 标准动作**：Skip / Map / Abort 三动作；Retry 不单独建模。
8. **跳过错误 Track / Clip 后 payload 完整性**：Skip = 不出现于 payload；至少保留 1 个有效 Track
   才能提交（全跳 = Abort）。
9. **Warning 是否支持"不再提示"**：第一版不做。
10. **Materializing 取消边界和原子性**：进入 Materializing 前可取消，进入后不可取消。
11. **格式专属配置**　各格式共享轨道与时间线选项模型，附加配置由各自的会话解释。
12. **S5 SingerMapping 暂缓**（2026-08-08）：复杂度偏高，待真实格式需求暴露后再评估。
13. **Issue API 剔除**（2026-08-08）：零落地 + 无真实需求，冻结范围外。
14. **LibreSVIP 走 stdio 而非 gRPC**（2026-08-08）：低频单向导入，常驻收益小；远期 C++ 移植。

## 已知限制与遗留事项

- 桥接格式**转换选项全默认**（stdio 交互问答无 GUI 通道）。
- 导入对话框的共享展示层已能容纳随格式变化的设置卡片和行，LibreSVIP 选项后续主要缺的是把参数从界面传到转换通道。
- libresvip 每次转换启动 5-6s（Python 打包，启动 = 解释器 + 30+ 插件注册）。
- **转换警告未展示**：libresvip 的 warningMessages（rpc 模式字段）在 stdio 模式不可得，
  转换信息损失（如参数曲线映射）用户无感知。
- 批量导入 / 拖放管线仍为 MIDI 专用，未 registry 化。
- `DspxUserInput` 命名略窄（已被 LibreSVIP 复用），冻结接受。
- Issue 机制未落地（见决策 13）。
- 部分既有翻译未完成（47 条，非本阶段引入）。

## 未来扩展方向

### 转换选项 GUI

stdio 模式的交互问答是唯一通道，选项 GUI 化有三条路：

1. **动态应答**：启动 `proj convert` 后解析 stdout 的提示序列，按用户在 GUI 面板的选择逐项应答。
   脆弱（提示文本随 libresvip 版本变化），仅适合少量固定选项。
2. **gRPC 升级**：`rpc server` + QtGrpc（Qt 安装器需勾选 Qt GRPC 组件）+ protobuf 工具链；
   `input_options` / `output_options` / `middleware_options` 为 JSON 字符串，可驱动 JSON Schema 表单；
   另有 `PluginInfos` 动态 catalog、`warning_messages`、批量 groups。DiffScope 参考实现：
   `LibreSVIPManager`（进程管理 / 下载 / sha512 校验 / 更新检查）、`LibreSVIPConversionWizard`、
   `JsonSchemaForm`、`proto/libresvip.proto`（均在 diffscope-project 仓库）。
3. **C++ 移植**（与下节合并）：选项直接成为库 API。

### libresvip C++ 移植（远期）

将 libresvip（Python + mypyc）按需翻译为 C++ 库内嵌（先 SVP / USTX），替换 `LibreSVIPConvertTask`
内部实现。影响面：仅 parse 实现替换，Session / Handler / 配置页契约不变（冻结范围不破坏）；
启动开销与进程边界消失，选项成为本地 UI 的天然通道。

### 其他

- 新原生格式接入步骤：注册 Handler（descriptor / probe / createSession / createConfigPage）→
  写解析 task（产物中间表示）→ 物化（原生 payload 语义）→ 菜单 / 打开对话框自动生效。
- 批量导入 / 拖放管线 registry 化（消除双管线）。
- Issue 机制：等真实格式需求时按决策 6-9 的语义落地。

## 关键文件

| 文件 | 说明 |
| --- | --- |
| `src/app/Controller/DocumentWorkflow/DocumentWorkflowController.h/.cpp` | 外层状态机 |
| `src/app/Controller/DocumentWorkflow/ProjectLoadSessionBase.h/.cpp` | Session 骨架 |
| `src/app/Controller/DocumentWorkflow/{MidiLoadSession,DspxLoadSession,OpendspxImportLoadSession,LibreSVIPLoadSession}.h/.cpp` | 格式会话 |
| `src/app/Controller/Tasks/{MidiParseTask,MidiReprocessTask,OpenDspxProjectTask,LibreSVIPConvertTask}.h/.cpp` | 后台解析任务 |
| `src/app/Modules/ProjectFormats/{IProjectFormatHandler,ProjectImportConfigPage,ProjectFormatRegistry,LibreSVIPFormatHandler,ProjectImportConfigDialog,UserInput}.h` | 注册与契约 |
| `src/app/Modules/ProjectConverters/{DspxConfigPage,MidiConfigPage}.h/.cpp` | 配置页 |
| `src/app/UI/Dialogs/Import/` | 导入对话框展示层：共享表单、轨道卡片、设置卡片与各格式薄表单 |
| `src/app/Model/AppOptions/Options/GeneralOption.h` | `libreSVIPPath` 配置项 |
| `src/app/UI/Views/MainTitleBar/MainMenuView.cpp` | 菜单入口与打开对话框过滤器 |
