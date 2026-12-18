# spec 2.4 迁移新增部分审计报告

> 历史快照：本报告记录对 `origin/main`（`067bac6ad`）→ `synthrt/spec2.4-uptake`（`10d085b07`）
> 的审计，条目是否已修复以当前代码与 CI 为准。当前接入状态见 [synthrt-main-migration.md](synthrt-main-migration.md)。

审计对象：`origin/main`（`067bac6ad`）→ `synthrt/spec2.4-uptake`（`10d085b07`）的净新增内容，
269 个文件、+12511/−3865 行。全部结论只读得出，未做任何修复。

审计编排：6 个互不重叠的只读域（构建打包链、引擎与语言库、推理核心、推理工具与歌词抽取、
自动化与界面、测试与文档），外加一轮对抗式复核（专找反例推翻 P1 断言）。主代理对每条 P1
逐条实测复核。复核推翻了 1 条、修正了 5 条，已按修正后的措辞收录。

## 一、结论总表

| 级别 | 数量 | 概要 |
|---|---|---|
| P1 | 4 | Debug 插件静默回退、vocoder 能力丢失、离屏跳过致 CI 失明、tagger 规则偏差 |
| P2 | 25 | 契约断供、错误信息退化、死路径、文档漂移、测试门禁失效、单实例锁竞态 |
| P3 | 16 | 死代码、单一真相源重复、冻结实现细节、PID 复用判活 |

无 P0：没有发现会让主干构建或 DML 打包必然失败的新增缺陷。

## 二、P1 详情

### P1-1 Debug 构建静默回退 release 插件树

- 证据：`cmake/LiteBuildApi.cmake:243-251`（`set(_lite_plugin_tree "${_lite_plugin_release}")`，
  仅当 debug 目录存在才覆盖）、告警分支 `:301-305` 只在 release 与 debug 都缺失时触发。
- 新增性：`git diff origin/main HEAD -- cmake/LiteBuildApi.cmake` 中该段全为 `+`。
- 影响：release-only 或被剪枝的 vcpkg 树会让 Debug 包带上无 `d` 后缀的 release 插件，
  Debug 宿主按 `d` 名查找必然失败，运行时表现为语言与分析器全部不可用，构建期无提示。
- 现状：本机 `vcpkg/installed/x64-windows/{lib,debug/lib}/synthrt-{dsinfer,wolf,otter}/plugins`
  四者皆存在，未触发。
- 建议：`_lite_debug_only` 且 debug 树缺失时改成 `FATAL_ERROR` 或至少 WARNING。

### P1-2 vocoder 的 pitchControllable 能力丢失

- 证据：`src/libs/SynthrtEngine/VoicebankCatalog.cpp:362-365` 对 `Vo::Onnx::Configuration`
  只读 `sampleRate`；`SingerCapabilities`（`VoicebankCatalog.h:46-97`）无该字段；
  `src/app/Model/Utils/ParamUtils.cpp:85` 为 `value_or(true)`。
- 契约依据：固定版本 synthrt 的 `dsinfer/Api/Inferences/Vocoder/1/VocoderOnnxApiL1.h:52`
  有 `bool pitchControllable = false;`（"whether the vocoder accepts an independently
  modified pitch curve"）。
- 回归性质：`origin/main` 的 `PackageManager.cpp:432` 曾
  `summary.vocoderPitchControllable = importedStageFlag(...)`，迁移后不再填。
- 影响：声明 `pitchControllable=false` 的声库仍显示 ToneShift 参数，用户设置后无效果。
- 修正说明：`SingerCapabilitySummary` 本身有这个字段（`SingerInfo.h:47`），缺的是解析层与生产端。
- 建议：`capabilitiesOf` 读 `config->pitchControllable`，`SingerCapabilities` 加字段，`summaryOf` 投影。

### P1-3 离屏 QSKIP 让三条产品行为在 CI 失明

- 证据：`tst_speaker_mix.cpp:92`、`:217`、`:441` 与 `tst_fill_lyric.cpp:582` 四处
  `QSKIP(... requires a real window system)`，覆盖 2+2+5+2 行数据。
- 反证：`tst_fill_lyric.cpp:582` 的理由不成立——`typeText()`（`:71-82`）在同文件 `:103`、`:114`、
  `:198`、`:242`、`:402` 处离屏下正常使用且不跳过；真实失败断言是 `editor->hasFocus()`。
- 影响：剪辑改名目标与 undo、混声预设按目标应用、预设菜单语言修复确认、歌手变更不丢编辑
  四条行为在 Windows/Linux 门禁中永不执行，回归静默变绿。macOS 因整套注册为 `NATIVE_GUI`
  （`src/tests/TestApplicationGui/CMakeLists.txt:63`）仍覆盖。
- 说明：这四处守卫是本次会话为让 `TestApplicationGui` 转绿而加的，属新增技术债。
- 建议：修夹具时序或收窄跳过条件到真正失败的交互，而不是跳过整个函数。

### P1-4 tagger 拼音正则与 cmn 路由音节集不一致

- 证据：`src/app/Modules/FillLyric/configs/tagger/cmn.json:5` 新增的拼音音节正则。
- 实测（以 `wolf/packages/wolf-lang-cmn/assets/ds-zh-pinyin-lite.txt` 首列 615 条为基准）：
  - 漏 24 条：`bve chyi cyi dve fve gve hve jue kve lve mve nve pve que ryi shyi syi tve
    wyu xue yue ywu zhyi zyi`（ü 系列在路由表里写作 `ue`/`ve`，规则只认 `ü`）。
  - 过宽 273 个形式（864 个可选组合中不在表内的），样例：`zhiang zhiong chiang chü chia
    shiu iang ia ü v`。
- 影响：`xue`/`yue`/`jue`/`que` 这类高频音节仍判 unknown，被 `eng.json:9` 的拉丁规则先命中，
  与「拉丁输入按 cmn 解析」的目标相反。
- 说明：该规则同样是本次会话为修歌词用例而加的。
- 建议：改为从路由音节表派生的闭集（`dict`/`array` 规则），并补用例覆盖 `xue`/`yue`。

## 三、P2 详情

### 引擎与包管理

1. `src/libs/SynthrtEngine/SynthrtEngine.cpp:206-207` — 二次 `initialize()` 先析构旧 unit
   再替换借用它的 `language` 与 `packages`，与 `shutdown()`（`:389-402`，"must be destroyed
   before the unit"）相反，违反 `PackageHandle.h:48-50` 契约。可达性：`InferEngine.cpp:84`
   用 `call_once` 且 `dispose` 先 `shutdown()`，全仓无第二次调用，属 API 级潜在缺陷。
2. `src/libs/SynthrtEngine/VoicebankCatalog.cpp:388` — `wolf::SingerLanguages::read` 失败只走
   `if` 真分支，无 else、无日志，歌手退化为零语言且原因不可观测，与迁移文档 §5「不可用语言
   向用户显示原因」冲突。
3. `src/libs/PackageManager/PackageManager.cpp:262` — 已安装但缺阶段的歌手被标 `Missing`，
   `LanguageCompatibility.cpp:65-69` 据此显示「The singer package is not installed」，结论错误。
4. `src/libs/PackageManager/PackageManager.cpp:64-77` — `summaryOf` 不再填 `effectivePhonemes`
   （`origin/main:437-438` 曾填），`ProjectAutomationDtos.cpp:223` 该维度恒空。
   等价源 `SingerCapabilities::singablePhonemes`（`VoicebankCatalog.h:92`）未映射。
5. `src/libs/SynthrtEngine/SingerPipeline.cpp:39-51` — 初始化失败分支 `created.take()` 后
   `return`，未 `delete executive`，每次重试累积一个由 pipeline 拥有的执行器。
6. `src/libs/SynthrtEngine/SynthrtEngine.cpp:427` — `ReuseLoaded` 在扫描成功前就
   `setPackagePaths`，失败后（`:433-439`）已永久改变现役 unit 的解析路径。
7. `src/libs/SynthrtEngine/SynthrtEngine.cpp:692` — `const` 成员经 `SynthrtEngine::instance()`
   发信号，注册表已撤销时 `instance()` 会 `qFatal`；且未初始化路径也发 route 失败信号，
   与 `SynthrtEngine.h:173` 注释不符。
8. `src/libs/PackageManager/PackageManager.cpp:217` — 所有刷新失败都归为
   `MetadataBackendNotInitialized`，I/O 错误无法区分。
9. `src/libs/PackageManager/PackageManager.h:44` — `std::call_once` 使首次失败后无法重试，
   后续 `initialize()` 的 searchPaths 被静默忽略。

### 推理

10. `src/app/Modules/Inference/Tasks/InferStageModel.cpp:18-27`、`:49-53` — 三个失败分支只
    `qCritical` 不写 `error`（`:36-37` 连日志都没有），四个任务把它当失败原因上报
    （`InferDurationTask.cpp:125` 等），日志里表现为 `Task failed: ` 后面为空。
11. `src/app/Modules/Inference/Tasks/InferPitchTask.cpp:167` 等四处 — 驱动错误链被替换为固定
    串 "did not finish"，`origin/main` 同位置写的是 `result->error.message()`。
12. `src/app/Modules/Inference/InferEngine.cpp:466-471` — 释放路径只丢租约不再
    `unloadVoicebank`，容量与空闲策略不再约束包级资源，日志丢 `packagesUnloaded/packagesInUse`。
    属有意取舍，但设置项语义需重新声明。
13. `src/app/Modules/Inference/Tasks/GetPhonemeNameTask.cpp:148-152` — 仅发音层路由直接
    `success = true` 且不写 `errorMessage`，音符静默无音素。是否属设计待确认。

已推翻：`InferTaskCommon.cpp:122` 持锁调 `stop()` 被判死锁风险——固定版本 synthrt 的
`ContribExecutive::stop()` 只做 `quit()` 转发，`OnnxSession::quit()` 仅 `terminate()`，
等待另有 `wait()`；`ITask::stop()` 文档也是「Requests cancellation」。故不成立。

### 界面与自动化

14. `src/app/UI/Views/Common/LanguageComboBox.cpp:19` 与 `:31` — `kUnavailableRole` 与
    `kUnavailableReasonRole` 都等于 `Qt::UserRole + 2`。合并引入（上游 `origin/main:17` 一个，
    迁移侧 `147cc56ba:34` 一个）。当前两条 API 各有独立使用方且各自先 `clear()`，覆盖尚不可达，
    属取值冲撞隐患。建议 reason 改 `Qt::UserRole + 3`。
15. `LanguageComboBox.cpp:224` — 新增的 `unavailableLanguages()` 生产代码零调用，
    与 `setConversionLanguages` 通路并立。
16. `ClipEditorToolBarView.cpp:191-192` — 接 `languageRouteFailed` 后调用的
    `refreshLanguageComboPresentation`（`:734`）读的是扫描期固定投影，运行期失败后外观不变，
    刷新为空转。
17. `ExtractionAutomationAdapter.cpp:337-339` — `model_id` 只接受当前已配置的分析器，
    而 `PublicAutomationHostAdapter.cpp:1446` 把全部已安装分析器列进 `models[]`，两者矛盾。
18. `AppOptionsAutomationAdapter.cpp:758-766`（同构 `SettingsAutomationFacade.cpp:465`）—
    默认歌词候选取自用户覆盖表的 key，内置表 `DefaultLyricRules.h:13` 缺席，清空后该语言
    从 `language_candidates` 消失。
19. `src/tests/...` 与 `docs/...` 的四条文档漂移：
    - `docs/plans/synthrt-main-migration.md:68-70` 与 `:101-102` 并存「24/25」与「25/25」两个验收结论。
    - `src/tests/resources/README.md:8` 称夹具声明了默认歌词，实际 `tst_package_catalog.cpp:122` 断言为空。
    - `docs/guides/synthrt-wolf-otter-integration.md:78-81` 与
      `docs/automation/.../spec24-connector-contract-changes.md:26-32` 对 `packages.refresh`
      终态给出相反定性。
    - `spec24-connector-contract-changes.md:55` 的 `language_id 47` 实测 39。
20. `AGENTS.md:17` 要求 Qt 6.12.0+，当时 `.github/workflows/tests.yml:43` 为
    `QT_VERSION: '6.11.2'`（后续已在 `3534ff855` 更新为 `6.12.1`）。

### 测试门禁

21. `src/tests/TestApplicationGui/tst_fill_lyric.cpp:153` — 断言退化为「废弃字段为空」
    （`g2pId.isEmpty()`），违反 AGENTS.md Testing principles 的「不要只断言废弃字段不存在」。
22. `src/tests/TestModelResources/tst_model_resources.cpp:261-263` — 未把被调方的
    `return 77` 翻译成 `QSKIP`，缺运行时环境时报 FAIL 而非 SKIP。
23. `src/tests/TestApplicationWorkflows/tst_clip_inference.cpp:920` — `QTest::qWait(100)`
    固定等待，违反「bounded, event-aware waits」。
24. `docs/plans/synthrt-main-migration.md:81-84` — 记录了一条被删除的契约用例，但无恢复判据。

## 四、P3 清单

- `SynthrtEngine.cpp:237` `releaseLanguageHandles()` 全仓无调用。
- `PackageManager.cpp:295` `m_catalogGeneration` 只自增不读。
- `LanguageBridge.cpp:99-101` 取消令牌从不 cancel；`languagesOf` 仅测试引用。
- `VoicebankCatalog.cpp:449` 等处 `as<T>()` 之后的空指针检查是死分支（`as` 是 `static_cast`）。
- `ReservedPhonemes.h:13` 与 `EditorMarkers.h:11` 与 `Note.cpp:199` 三份保留标记硬编码。
- `InferEngine.h:43` `InferEngineInitInput` 四字段死，仅 `selectedGpuId` 被读。
- `InferEngine.cpp:176` 加锁写、无锁读。
- `InferEngine.cpp:427` 淘汰请求在早退分支前被 `exchange(false)` 消费。
- `InferAcousticTask.cpp:95-127` 与 `InferCacheUtils.cpp:99-129` 两套缓存查找。
- `PronunciationText.cpp:25-32` 候选不去重、不剔除与发音相同的项。
- `G2pService.h:18` `g2pId` 恒空仍被写回（`LyricTab.cpp:144` 等）。
- `GpuCatalog.cpp:37-40` 与新映射重复（`InferEngine.cpp:180-185`、`InferencePage.cpp:44-49`）。
- `ExtractorUtils` 已删但 `translation_zh_CN.ts:5791/5796` 仍引用。
- `AudioSlicer.cpp:38` 尾部按整窗归一，末帧电平被低估。
- 冻结实现细节的测试：`tst_general_option.cpp:30`（数量 4）、`tst_two_level_combo_box.cpp:129-135`（下标）、
  `tst_syllabification.cpp:291`（顺序）、`tst_registry.cpp:2148-2155`（用被测实现推期望值）。

## 五、本次会话自身引入的问题

| 问题 | 证据 | 判定 |
|---|---|---|
| tagger 拼音规则漏 24 条、过宽 273 形式 | `configs/tagger/cmn.json:5` | P1-4 |
| 4 处离屏 QSKIP，理由与同文件用例矛盾 | `tst_speaker_mix.cpp:92/217/441`、`tst_fill_lyric.cpp:582` | P1-3 |
| 删除迁移侧矛盾断言 `syllable() != lyric` | 该行仅 `147cc56ba` 有，`origin/main` 无 | 判定：删除正确（与 `QCOMPARE(syllable(),"la")` 冲突），但应在报告里点明 |

## 六、复核结论

- 维持：Debug 插件静默回退、vocoder 能力丢失、effectivePhonemes 断供。
- 修正后收录：wolf onnx 依赖（特性求并集，失败点在 vcpkg 构建 wolf 的 configure，非消费方）、
  二次 initialize（生产不可达，降 P2）、LanguageComboBox role（别名真但覆盖不可达）、
  tagger 正则（数字对、原样例 9/11 错误）、InferStageModel（三个分支、上报只是日志）。
- 推翻：`InferTaskCommon.cpp:122` 持锁 `stop()` 的死锁风险。

## 七、建议修复顺序

1. P1-4 tagger 规则换闭集（影响真实歌词路由，改动面小）。
2. P1-2 vocoder 能力补回（一条链路三个点）。
3. P1-1 Debug 插件缺失改成显式失败。
4. P2 的契约断供三条：`effectivePhonemes`、语言读取失败上报、`Missing` 状态语义。
5. P2 的错误信息三条：`InferStageModel` 回填 `error`、驱动错误链、`GetPhonemeNameTask` 反馈。
6. P1-3 与测试门禁四条：先定位菜单/焦点时序真因，再决定是否保留跳过。
7. 文档漂移四条与 P3 清理集中一批。

## 八、第二轮：覆盖补全与亲验结果

第一轮的域切分漏了 6 个文件（`src/app/Bootstrap/*`、`src/app/main.cpp`、
`src/app/Resources/translate/translation_zh_CN.ts`），本轮补审。

### 新增发现

- [P2] `src/app/Bootstrap/SingleInstanceCoordinator.cpp:709-717` — 陈旧锁恢复存在 TOCTOU
  竞态：先 `getLockInfo` 加 `ProcessProbe::isAlive` 判定持有者已死，再
  `removeStaleLockFile()` 无条件删文件，中间若另一实例完成同类恢复并取到锁，本实例会把
  它的有效锁删掉，形成双实例窗口。建议：删除前重读锁文件内容并与快照比对，不一致则放弃恢复。
- [P3] `src/app/Bootstrap/ProcessProbe.h:21-31` — 仅按 PID 判活，PID 复用会误判
  （`Restarter::waitForPredecessor` 因此空等 30 秒，陈旧锁恢复因此永久退回 Secondary）。
  建议：补进程启动时间或名称比对。
- 其余新增内容未发现问题：`main.cpp` 的 SIGPIPE 忽略限定在非 Windows 平台，`Restarter`
  的继承者等待有 30 秒上限并清除环境变量，`waitForPredecessor` 在事件循环前调用；翻译表
  新增条目未指向已删文件（失效引用是既有条目，见 §四）。

### 亲验修正

- §三第 7 条「未初始化路径也会发 `languageRouteFailed`」不成立：`SynthrtEngine::convert`
  的 `the engine is not initialized` 分支直接 `return`，不经过发信号代码块。其余部分
  （`const` 成员经 `instance()` 发信号、注册表撤销后 `qFatal`）成立。
- §三第 19 条的「`packages.refresh` 终态两文相反」降为 P3：`docs/guides/synthrt-wolf-otter-integration.md:78-81`
  表述精确，偏差在 `spec24-connector-contract-changes.md:30` 的「失败也返回 `succeeded`」
  缺少「单包加载失败」限定。

### 亲验成立的 P2

| 条目 | 证据 |
|---|---|
| 语言映射读取失败被吞 | `VoicebankCatalog.cpp:388` 的 `if` 无 else |
| 已安装但缺阶段标 Missing | `PackageManager.cpp:262-263` |
| pipeline 执行器泄漏 | `SingerPipeline.cpp:43-49` 失败即 return，`tried=false` 允许重试 |
| ReuseLoaded 提前改路径 | `SynthrtEngine.cpp:427` 扫描前调用，失败不回滚 |
| `unavailableLanguages` 死路径 | 全仓仅声明与定义两处命中 |
| 路由失败刷新空转 | `ClipEditorToolBarView.cpp:189-192` 队列连接到读静态投影的刷新 |
| `model_id` 被锁死 | `ExtractionAutomationAdapter.cpp:337-343` |
| 默认歌词候选缺内置值 | `AppOptionsAutomationAdapter.cpp:758-762` 只取覆盖表 key |
| 文档漂移三条 | `language_id` 实测 39 不等于 47、迁移文档 68 与 101 行结论并存、`resources/README.md:8` |
### 待确认收敛

- `ExtractTask::terminate()` 持 `m_analyzerMutex` 调 `m_analyzer->stop()` 的互等疑虑不成立：
  otter `AnalysisExecutive.h:52-55` 与 synthrt `ContribExecutive::stop()` 都把 `stop()` 定义为
  取消请求，阻塞等待走 `waitForFinished()`。与 §三 中对 `InferTaskCommon` 的推翻同因。
## 九、wolf/otter 端口更新时的额外发现

wolf 与 otter 各前进一个提交（709b312、9248c3c，都是移除 applocal 安装钩子），已更新端口并验证
（见提交 `d7025a3fe`）。更新过程中确认了一条与本次更新无关、但影响发布产物的既有缺陷：

- [P1] `dist/stage/dml/bin/plugins/wolf/inferenceinterpreters/lua/wolflua.dll` 直接导入
  `lua51.dll`（`dumpbin /DEPENDENTS` 实测），而 `lua51.dll` 在整个
  `dist/stage/dml` 下与 `build/Debug/out/bin` 下都不存在，只在
  `vcpkg/installed/x64-windows/{bin,debug/bin}` 中。测试通过是因为 ctest 把 vcpkg 的 bin
  前置到了 PATH，安装后的程序没有这条路径。
- 成因：lite 的运行库部署是按「目标自身链接的依赖」收集（applocal），插件独有的依赖
  （lua51、re2、cpp-pinyin2、abseil）不在其中；`packaging/windows/build-installer.ps1:276-284`
  只比对 staging 与构建产物目录，两侧同时缺件时静默通过。
- 影响：发布版加载该插件失败，依赖 Lua 推理解释器的语言能力在安装版中不可用。
- 说明：该缺陷在迁移前就存在，与本次端口更新无关（staging 快照早于更新，且 wolf 被移除的
  安装钩子写入的是 vcpkg 的 bin，lite 的 staging 从不从那取件）。
- 建议：把「已部署插件 DLL 的导入依赖」纳入部署与打包校验，而不是按端口名硬编码清单。
