# PR 192 彻查与严谨测试报告

> 历史快照：本报告记录 2026-12-17 的审计状态，提交号、测试计数与 PR 描述草稿均为当时值，
> 不随分支更新。当前接入状态见 [synthrt-main-migration.md](synthrt-main-migration.md)，
> 当前 PR 描述以 GitHub 上的 PR #192 为准。

快照：本地 HEAD `fb926646c`（分支 `synthrt/spec2.4-uptake`），PR 已发布头 `efccfe8a4`（52 提交），
上游 `origin/main` = `8a2d731f1`。行号引用前请按当前工作区复核。

## 一、结论

1. **PR 已发布状态是旧的。**（事实）本地分支比 PR 头领先 **75** 个提交，且落后 `origin/main` **0** 个提交。
   GitHub 显示 `CONFLICTING` 是因为远端分支停在 `efccfe8a4`，而 main 已前进到 `8a2d731f1`。
   要让 PR 反映当前成果必须推送，本轮未推送。
2. **代码层面无旧架构残留。**（事实）`ds::session::`、`srt::g2p::`、`srt::s2p::`、`VoicebankSession`、
   `dsinfer/Api/Languages`、`dsinfer/Session`、`dsinfer/Core/Engine` 全仓 **0** 命中。
   `dsinfer/Api/Inferences/**` 的 36 处命中是 spec 2.4 保留的推理 API，不是残留。
3. **测试通过。**（事实）全量 `ctest -j 4` 25/25 通过一次，并发 G2P 用例连跑 20 轮共 80 行断言全绿，
   原生桌面套件单独运行通过。另一次 `-j 4` 全量里 `TestNativeDesktop` 因窗口焦点竞争失败一次，
   单独复跑通过，判定为环境偶发。
4. **PR 描述有多处过期。**（事实）见 §三，含三处固定版本、变基说明、补丁数量、测试计数与一条功能边界。
5. **合并语义无丢失。**（事实）22 个冲突相关文件逐条比对，上游多窗口架构与迁移侧 API 同时保留，
   唯一实质问题是并发用例的英文行断言因 `LanguageBridge::Result` 无 `lyric` 字段而弱化（§四）。
6. **多窗口接线复核：两处 P1/P2 不成立。**（事实）窗口析构不触发全局任务终止，`allDone` 只在进程退出路径发出。

## 二、PR 描述逐条核对

| PR 描述声明 | 实测 | 判定 |
|---|---|---|
| synthrt `3d82829ad`、wolf `a6f94af8`、otter `6c9b8a0b` | synthrt `f6476669`、wolf `709b312d`、otter `9248c3cd` | 过期 |
| 「当前提交 `efccfe8a4` 已基于 main 合并后的 `c3bb0bcdb` 变基」 | 本地 `fb926646c`，超前远端 75、落后 main 0 | 过期 |
| 安装树 35 个插件 DLL、15 个 wolf 语言包 | `build/Debug/out/bin/plugins` 35 个（dsinfer 11、otter 6、wolf 7、Qt 10）、`wolf/packages` 15 个 | 成立 |
| 「talcs 的 6 个补丁和 RtMidi 的 1 个补丁」 | talcs 3 个（`fix-loop-position`、`fix-clip-series-read-serialization`、`fix-finished-audio-source`）、RtMidi 1 个 | 过期 |
| 「`TestModelResources` 19 passed / 0 failed / 2 skipped」 | 实测 18 passed / 0 failed / **3** skipped | 过期 |
| 文档入口 `docs/README.md`、集成指南 `#自动化与配置兼容性` | 两者均存在（`docs/guides/synthrt-wolf-otter-integration.md:69`） | 成立 |
| 「判定集中在 `Language::isEditorMarker`」 | `src/libs/Language/EditorMarkers.h:13`，填词路径在 `G2pService.cpp:73` 使用 | 成立 |
| 「声库自定义保留字尚未接入填词过滤，代码中保留 TODO」 | **已接入**：`ReservedPhonemes::of()` → `SynthrtEngine::reservedPhonemesOf()` → 强制项并声明项 | 过期 |
| 「完整 Windows 打包流程通过，产物 60.47 MB、SHA-256 …」 | 未复核：前置检查通过到 VC++ 可再发行包这一步即停（`build-installer.ps1:117` 要求 `-VcRedistPath` 或 `VC_REDIST_X64`），该文件属用户资产，本轮未提供 | 未证实 |
| 「本期新增文档只保留 7 份当前状态说明」 | 相对 `origin/main` 新增文档 8 份（含 `docs/plans/README.md` 索引），另加本轮三份审计报告 | 近似成立（7 与 8 之差取决于是否把索引算入） |

## 三、需要处理的过期项

1. **PR 描述更新**：三处 pin、变基说明、talcs 补丁数（6 → 3）、`TestModelResources` 计数（19/2 → 18/3）、
   以及「声库自定义保留字尚未接入填词过滤」这条功能边界。
2. **`src/libs/Language/EditorMarkers.h:11` 的 TODO 已过时**：原文写「Once the editor reads that declaration」，
   而当前编辑器已经读取该声明（`reservedPhonemesOf` 合并了 `capabilities.reservedPhonemes`）。
   注释与实现漂移，应改写为当前状态说明，或删除该 TODO 并把残留的「硬编码强制项」说明挪到权威位置。
3. **推送决策待用户拍板**：代码已可快进推送（0 落后），但仓库纪律禁止自行 push。

## 四、合并语义复核结论

22 个冲突相关文件逐条比对（`audit-merge-semantics` 只读审计 + 主代理抽验）：

- **上游多窗口架构零回退**：`ObjectContext::connect`（21 处）、`SingletonRegistry::Scope`、按窗口文档上下文、
  非阻塞错误对话框、`projectWindowMode` 全部在位。
- **迁移侧 API 零回退**：禁用符号 0 命中。
- **唯一实质问题（P3，测试强度）**：`src/tests/TestApplicationWorkflows/tst_clip_inference.cpp:1010-1029` 的
  并发用例里，英文行只剩「非空、不等于原词、首尾不同」三条断言。原因是 `LanguageBridge::Result`
  （`src/libs/SynthrtEngine/LanguageBridge.h:37-45`）没有 `lyric` 字段，上游原本的逐词回带断言无法照抄。
  中文行仍按 index 对照预期音节，且用例保留了两线程真并发、逐 index 尺寸对齐、工程快照与撤销栈不变这几条
  强断言，因此「结果串位」这类缺陷在中文行可被捕获，英文行不能。
- 两处既有差异不是本次合并造成：`GeneralOption.h` 缺 `gameDir`/`rmvpePath`（迁移期清理死选项，全仓 0 引用）、
  缺 `g2pOnnxSessionTranslatesInputsAndRecoversAfterFailure`（依赖已移除的 `srt::g2p::` 类型，
  由 `g2pConversionRecoversAfterInvalidRoute` 替代）。

## 五、多窗口接线复核（含对审计结论的推翻）

- **P1「关闭窗口会终止其它窗口任务」不成立。**（事实）`AppContext.cpp:628-640` 的 `drainTasks`
  只在 `!m_process`（进程上下文析构）时执行，窗口上下文两个分支都不进入，因此窗口关闭不会调用
  `TaskManager::terminateAllTasks()` 或 `wait()`。
- **P2「`MainWindow::onAllDone` 会被任一窗口的任务完成触发」不成立。**（事实）`allDone` 由
  `TaskManager::onWorkerWaitDone()` 发出（`TaskManager.cpp:107-110`），而 `waitDone` 只在
  `BackgroundWorker::wait()`（`TaskManager.cpp:12-21`）里发出，该函数仅被 `TaskManager::wait()` 调用，
  后者只出现在进程退出路径。
- **P2「`TaskWindow` 用全局下标删本窗口行会错位」不成立。**（事实）每个 `TaskWindow` 在构造时按
  `taskManager->tasks()`（全局列表）全量填充，之后对 `Added`/`Removed` 做同样的增量操作，
  所有窗口镜像同一顺序，`index` 一致。它的实际问题是「显示全进程任务」这一设计选择，不是错位缺陷。
- **P3 保留**：`ThemeManager`、`LogBus`、`UiLanguageManager`、`TaskManager` 都不是注册表对象（进程级静态），
  与窗口级接收者用普通 `connect` 连接时，回调跑在发起窗口的上下文里。抽查的槽体目前只碰 widget 与调色板，
  属潜在问题而非现存缺陷。

## 六、测试证据

| 项目 | 结果 | 证据 |
|---|---|---|
| 全量 `ctest -j 4`（依赖重装后） | 25/25 通过 | `.tmp/ctest-d1full.log` |
| 全量 `ctest -j 4`（第二轮） | 24/25，`TestNativeDesktop` 焦点相关失败 | `.tmp/ctest-rigor1.log` |
| `TestNativeDesktop` 单独复跑 | 通过（106.49 s） | `.tmp/ctest-native.log` |
| 并发 G2P 压力 | 20 轮 × 4 行 = 80 PASS / 0 FAIL | `.tmp/stress-g2p.log` |
| `TestModelResources` 直接运行 | 18 passed / 0 failed / 3 skipped | `.tmp/modelres.log` |
| 全量 `ctest -j 1`（串行干净基线） | **25/25 通过** | `.tmp/ctest-serial-full.log` |

说明：`TestNativeDesktop` 的失败断言是 `QTest::qWaitForWindowFocused(&child)` 超时，属依赖前台焦点的用例，
与本轮改动无关。串行全量 25/25 通过，与该次失败形成对照。

## 七、未完成与建议

- 串行全量（`-j 1`）已跑完：25/25 通过，与并发下的 24/25 对比可确认失败源于焦点竞争而非代码。
- 英文行并发断言可加强：给 `eng` 行提供已知读音预期（例如词典词与未登录词各一），
  使串位缺陷也能被捕获。
- 完整打包流程（`build-installer.ps1`）与产物哈希未复核，PR 描述里的大小与 SHA-256 仍是旧数据。

## 八、多窗口同时改歌词的实测（本轮新增）

### 新用例

ApplicationWorkflowTests::twoWindowsFillLyricsConcurrently（src/tests/TestApplicationWorkflows/tst_clip_inference.cpp）：

1. 在同一个进程里用 AppContext(*context) 建第二个项目窗口，它与进程上下文共享 SynthrtEngine、InferEngine、
   PackageManager，但拥有自己的 AppModel、HistoryManager 与撤销栈。
2. 在第二个窗口里通过 documents().commitNewDocument() 建工程、
otes().insertNotes() 插音符。
   注意：切片器会跳过缺音素信息的音符（SingingClipSlicer.cpp 的 hasMissingPhonemeInfo 分支），
   所以草稿必须带 phonemes.nameSeq/offsetSeq，否则 pieces() 永远为空。
3. 两个窗口各自用自己的上下文作用域，在两个工作线程上**同时**通过 G2pService 走共享引擎做 G2P 转换，
   用 QSemaphore 栅栏保证两者真的重叠。
4. 转换结果回到 GUI 线程分别写入各自窗口的音符（歌词对话框的写入路径本来就在 GUI 线程），
   再断言：两个窗口的发音互不相同、第一个文档的工程快照在第二个窗口写入后完全不变、
   两个窗口各自保留自己的歌词。

### 加强既有并发用例

uiltInG2pKeepsConcurrentLyricsAligned 原本对英文行只有「非空、不等于原词、首尾不同」三条弱断言，
无法发现结果串位。现在增加**跨轮一致性**检查：把倒序输入那一轮的结果反转后必须逐词等于正序那一轮的结果。
这是纯一致性断言，不依赖词典具体读音，能直接抓住跨线程污染。

### 测试证据

| 项目 | 结果 | 证据 |
|---|---|---|
| 	woWindowsFillLyricsConcurrently | PASS | .tmp/twowin5.log、.tmp/twowin-proof.log |
| 加强后的 uiltInG2pKeepsConcurrentLyricsAligned 两行 | PASS | .tmp/twowin-proof.log（Totals 5 passed） |
| TestApplicationWorkflows 整个目标 | 通过 | .tmp/ctest-workflows.log |
| 全量 ctest -j 4 | 24/25，唯一失败是 TestNativeDesktop | .tmp/ctest-twowin-full.log |
| TestNativeDesktop 单独复跑 | 通过（100%） | .tmp/ctest-native2.log |

TestNativeDesktop 在并发下的失败**每次不同**：一次是 cancelingExitKeepsTheRemainingProject(save-then-cancel)
的 qWaitForWindowFocused 超时，另一次是 hiAnchorSelectionMovesTheGroupAtomically(edge-scroll)
的 canvas.startTick() > startTick 不成立。两次单独运行都通过，说明该目标依赖真实窗口焦点与渲染时序，
不适合与其他目标并发跑，不是本分支的回归。

### 同批修正

src/libs/Language/EditorMarkers.h 的 TODO 已过时（编辑器现在会读取声库声明），改为说明两个来源的分工：
本函数只覆盖编辑器语法与强制停顿时标记，声库声明的保留键由 `ReservedPhonemes` 合并处理。
## 九、并发用例的稳定性与接线复查（本轮补充）

### 稳定性

| 项目 | 结果 | 证据 |
|---|---|---|
| 新用例 + 加强版并发用例连跑 15 轮 | 15 × 5 行 = **75 PASS / 0 FAIL** | `.tmp/stress-twowin.log` |
| 全量 `ctest -j 1` 串行 | **25/25 通过** | `.tmp/ctest-serial2.log` |

新用例还补了一条隔离断言：第二个窗口写入后，第一个窗口的 `HistoryManager::nextUndoEntry()` 必须与写入前完全相同，
而第二个窗口在自己的上下文里必须有独立的撤销条目（提交 `a968f1b65` 之后追加）。

### ThemeManager 接线复查结论

`ThemeManager` 是未注册进 `SingletonRegistry` 的进程级单例（`src/libs/GUI/Theme/ThemeManager.cpp:26`），
`themeChanged` 同步发出，因此窗口级接收者的槽会在**发起刷新的那个窗口**的上下文里执行。全仓 19 处连接逐个体检：

- 槽体内容全部是界面刷新：重建图标、更新行/通道颜色、重设样式表、`scheduleSnapshot()`、`viewport()->update()`。
- 取用的单例只有 `ThemeManager` 与 `AppColorPalette`，二者都是进程级，与窗口无关。
- **没有一处**在槽内取 `appModel`、`appStatus`、Controller、`HistoryManager` 等窗口级服务。

结论：属潜在风险而非现存缺陷。若将来某处主题回调需要用窗口级服务，该连接必须改走 `ObjectContext::connect`。
## 十、Release 构建与测试覆盖（本轮补充）

- **Release 预设可构建**（事实）。清理 `build/Release` 的旧缓存后（原缓存指向 `14.51.36231`，当前工具集是 `14.52.37025`），
  `cmake --preset release` 与 `cmake --build build\Release` 均 **0 错误**。
- **Release 不跑领域测试**（事实）。`CMakePresets.json:52` 把 release 预设的 `LITE_BUILD_TESTS` 设为 `OFF`，
  因此 PR 里「Release 安装树」的数字来自打包脚本，而不是测试运行。领域套件只在 debug 预设下执行。
- **`cmake --install` 单独跑不产出插件树**（事实）。插件安装受 `LITE_INSTALL` 控制（`cmake/LiteBuildApi.cmake:140,289`），
  release 预设不开启它，实测安装出 76 个文件、插件 DLL 为 0。PR 描述的「Release 安装树 35 个插件 DLL、0 个 PDB」
  必须用 `packaging/windows/build-installer.ps1` 复现，该脚本要求 VC++ 可再发行包路径，本轮未提供。

## 十一、G2P 就绪门控（合并审计的未证实项收敛）

合并语义复核曾留下一条未证实：迁移后不再有上游的 `ensureLanguageReady`，若某个调用点没有先确认语言可用，
行为可能从「懒加载后成功」退化为「报未就绪」。结论是**不构成回归**（事实）：

- 三个 `convert` 调用点（`G2pService.cpp:110`、`GetPhonemeNameTask.cpp:160`、`GetPronunciationTask.cpp:140`）
  都不预先调用 `canConvert`。
- 但 wolf 的会话在 `LinguistSession::acquire`（`src/lib/Session/LinguistSession.cpp:552-609`）内部按需构建执行体：
  没有空闲执行体时在锁外 `build`，因此不存在「必须先 prepared 才能转换」的前置状态。
- `LanguageBridge` 也没有独立的就绪阶段（`LanguageBridge::convert` 直接委派会话），所以上游那一步没有对应物。
- 三条失败路径各自有明确处理：`G2pService` 保留原歌词并告警，`GetPhonemeNameTask` 先用 `maxDepth` 判断发音-only 路由，
  `GetPronunciationTask` 记录逐音符错误。
## 十二、PR 描述更新草稿（待授权后替换）

以下草稿已由当前 PR #192 正文取代，提交号与验证数字保留为审计时的历史记录。

以下是按当前 HEAD `b77ed1c19` 重写的 PR 描述，数字均为本机实测。替换需要用 `gh pr edit 192`，属修改远端，未执行。

```markdown
## 概要

编辑器使用 synthrt 加载 spec 2.4 声库，通过 dsinfer 合成、wolf 处理语言、otter 执行音高和音符提取。
测试接入主分支的领域套件与三平台 CI，直接使用 spec 2.4 的仓库假声库。

## 实现

- 歌手、语言、声线和分析器按贡献及导入关系解析，支持保留音素、语言可达深度、声线映射和本地化名称。
  无效声明与不可用能力保留明确原因。
- 合成任务持有包与运行单元。声库重载在扫描、语言刷新和返回数据准备完成后发布快照，异常保留原目录。
  正在运行的任务保留所需资源，声学缓存从查询到交付复核缓存修订与目录代次。模型故障允许修复后重试。
- 音频分析统一解码、切片与工程时间换算。短读、清浊音数组不匹配、无效音高时序、越界音符时序及分析器空载荷报告任务失败。
- 统一 synthrt、wolf、otter、语言包与 ONNX Runtime 的端口和部署布局。升级替换插件与语言资源，
  Linux 清理不再需要的已登记依赖。三个 SDK 端口递归收集插件目录后再复制 PDB，Release 家族的符号清扫
  先按扩展名筛出 dSYM 目录再删除，避免误删插件树。
- 填词转换把连音符与停顿标记视为编辑器语法，判定集中在 `Language::isEditorMarker`。
  声库声明的保留键已接入填词过滤（`ReservedPhonemes` 合并强制项与声明项）。
- 语言转换按调用独占执行体，多个项目窗口可以同时转换。

## 多窗口

- 一个进程内支持多个项目窗口：进程上下文共享 `SynthrtEngine`、`InferEngine`、`PackageManager` 与 `AppOptions`，
  每个窗口拥有独立的 `AppModel`、`HistoryManager`、控制器与撤销栈。
- 进程级信号向窗口级接收者广播时使用 `ObjectContext::connect` 复建接收方的上下文作用域。
- 新增用例 `twoWindowsFillLyricsConcurrently`：两个窗口在同一进程内并发走共享引擎做 G2P 并写回各自歌词，
  验证工程快照与撤销栈互不污染。

## 上游补丁

synthrt、wolf、otter 分别固定为 `f6476669500df09e44c0f4615880b10d9b90914b`、
`709b312d6326d838132d8f8b75178cc9d5fd028b`、`9248c3cdef1921705e208813d409effee45fddcb`。
talcs 需要 3 个补丁（`fix-loop-position`、`fix-clip-series-read-serialization`、`fix-finished-audio-source`），
RtMidi 需要 1 个（`fix-coremidi-exception-specification`）。

## 验证

- Debug 预设：构建 0 错误，全量 `ctest -j 1` 25/25 通过，`-j 4` 除 `TestNativeDesktop` 外全绿
  （该目标依赖真实窗口焦点与渲染时序，单独运行通过）。
- 并发 G2P：新用例与既有并发用例连跑 15 轮，75 条断言全绿。
- `TestModelResources`：18 passed / 0 failed / 3 skipped。
- Release 预设：构建 0 错误（该预设关闭 `LITE_BUILD_TESTS`，不跑领域测试）。
- 部署树：`build/Debug/out/bin/plugins` 35 个插件 DLL，`wolf/packages` 15 个语言包。
- 完整打包（`build-installer.ps1`）需提供 VC++ 可再发行包，本轮未复现。

## 当前边界

- 声库 `defaultLyric` 已读取为元数据，实际默认歌词仍使用用户设置和内置值。
- CoreML 没有对应的运行时交付或设置入口。
- 真实分析器与发布声库审计需要另行提供模型资源，默认 CI 使用仓库假声库。
```
## 十三、剩余未证实项收敛（本轮）

### 多窗口下的推理缓存失效（主代理自查，事实）

- `InferCacheUtils::registrations()` 是进程级静态表（`InferCacheUtils.cpp:66`），每个窗口的模型在
  `AppContext` 构造时登记（`AppContext.cpp:130`），模型销毁时经 `destroyed` 自动注销。
- `collectActiveCacheFiles()`（`InferCacheUtils.cpp:208-214`）先取**全部已登记模型**的文件并集，再遍历
  所有模型的活动分段 → 一个窗口触发的清理不会删掉另一个窗口正在使用的缓存文件。
- `clearRegisteredCacheFiles()` 只清当前窗口模型的那一份（`appModel` 宏解析到当前上下文）✓。
- 两条 P3：`registrations()` 无锁，安全性依赖「全部调用方都在 GUI 线程」（`registerCacheFile` 来自
  `InferController::finishCurrentInfer*Task`，由状态机在主线程调用；`collectActiveCacheFiles` 来自选项页）；
  `invalidateModelCaches()` 递增**全局**修订，一个窗口修好模型会让所有窗口的旧缓存不可达（只影响命中率，
  文件随后由 GC 回收）。

### 迁移重写等价性（只读子代理 + 主代理抽验）

- `ExtractionAutomationAdapter.cpp`：**等价**。生命周期、取消/终止区分、结果丢弃、进度时机、多窗口 Scope、
  错误路径逐条对上；当前实现比上游多了 `markRunning` 失败后的 `cancel + notifyFinished`，`m_taskManager`
  由裸指针改为 `QPointer`，属改进而非丢失。
- `GetPronunciationTask` / `SynthrtEngine::convert`：**主体等价**（分组、过滤、写回、并发、信号条件逐条核对）。
- 新发现一条 P2 与三条 P3，均需拍板后才改：

| 级别 | 位置 | 差异 | 建议 |
|---|---|---|---|
| P2 | `GetPhonemeNameTask.cpp:148-153` | 发音-only 路由直接 `success = true`，音素为空且无错误说明 | 增加可区分的标记字段，或确认该路由在真实声库中是否可达 |
| P3 | `GetPronunciationTask.cpp:170-176` | 逐音符错误时保留预填的 `candidates = {lyric}`，上游清空为 `[]` | 错误分支显式清空 candidates |
| P3 | `GetPronunciationTask.cpp:171-192` | 失败诊断信息比上游少（无 g2pId/上下文/错误类型名） | 按需补日志字段 |
| P3 | `GetPhonemeNameTask.cpp:135-140` | 同语言后续音符的错误文案粒度不同（整请求失败也写入失败缓存） | 保留，或按音符细分缓存键 |

P3 的 `candidates` 差异已由主代理核对：预填在 `GetPronunciationTask.cpp:83-85`，错误分支 `continue`
（`:170-176`）确实不会覆盖它，而上游在同一分支调用 `normalize(pron, 空)` 得到空表。
## 十四、合并可行性与失败候选契约（本轮）

- **PR 推送后可直接快进合并**（事实）：`git merge-base --is-ancestor origin/main HEAD` 退出码 0，
  `HEAD..origin/main` 为 0、`origin/main..HEAD` 为 80。GitHub 上显示 CONFLICTING 只是因为远端分支停在旧头。
- **失败词的候选契约已固定**（事实）：`GetPronunciationTask` 逐音符转换失败时，`pronunciation` 与
  `candidates` 都保留原歌词（预填在 `:83-85`，错误分支 `:170-176` 不覆盖）。这一行为与上游不同
  （上游清空候选），但不是缺陷——它让发音编辑界面仍能显示文字来源。现有测试
  `tst_clip_inference.cpp` 的 unresolved 段已增加断言把该契约钉住，避免将来被当作无意差异改掉。
- 仍未拍板的一项：`GetPhonemeNameTask.cpp:148-153` 的发音-only 路由直接 `success = true`。
  该分支需要语言的可达深度仅为 Pronunciation 才会进入，仓库夹具的四种语言都有 onsets，因此现有测试无法覆盖。
