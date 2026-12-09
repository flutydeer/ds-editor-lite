# wolf 在多窗口下的 G2P 并发设计审计

快照：HEAD `125e0bf5d`（已合并 `origin/main` 的 `8a2d731f1 feat(editor): support multiple project windows in one process (#248)`），
wolf 端口固定 `709b312d6326d838132d8f8b75178cc9d5fd028b`。wolf 侧证据取自 `D:\projects\wolf` 的 `origin/main`。
行号引用前请按当前工作区复核。

## 一、结论

1. **正确性层面不需要应用层串行化。**（事实）wolf 的执行体池按调用发放独占执行体，会话之间不共享可变状态，
   进程级共享只剩两个自带锁的单例，且并发转换已用 ThreadSanitizer 验证。
2. **已移除一层多余的串行化。**（事实）合入上游时照搬的 `static std::mutex conversionMutex`
   是旧 dsinfer 插件层的补偿措施，迁移到 wolf 的会话池后已无对应风险，且会把两个窗口的填词与渲染
   排成串行。该互斥已在提交 `211ba56f9` 移除，全量 `ctest` 25/25 通过。
3. **仍待处理两件事。** 转换期间持有 lifecycle 共享锁的时长（事实）、执行体并发上限的资源策略（推断）。
   引擎级共享的取消令牌已按调用隔离（同上提交）。

## 二、需人工确认的关键点

- **D1 已采用「移除」**（提交 `211ba56f9`，全量 25/25 通过）。
- **D2 暂不引入并发上限**：先用观测数据决定（§六 H3）。
- **D3 已采用「按调用隔离」**（提交 `211ba56f9`）。
- **D4 是否把转换期的 lifecycle 锁改为快照保活**：改动面大，建议单独立项（§六 H2）。

## 三、多窗口架构事实

- **一个进程、一个 GUI 线程、N 个窗口上下文。** `AppContext(AppContext &process)`（`src/app/AppContext.cpp:99`）
  为每个窗口新建 `SingletonRegistry::Context`（`src/app/AppContext.cpp:110`）。
- **引擎是进程级共享对象**（事实）。窗口上下文不新建引擎，直接复用进程的实例：
  `src/app/AppContext.cpp:444-445` 的 `m_synthrtEngine = process->m_synthrtEngine;` 与
  `m_inferEngine = process->m_inferEngine;`。只有进程上下文创建它们（`src/app/AppContext.cpp:459`）。
- **同一份 `PackageManager` 也共享**：`src/app/AppContext.cpp:136-137` 起用 `process->m_packageManager`。
- **进程级发送者向窗口级接收者广播**需要作用域修正：`src/libs/Support/ObjectContext.h:32-51` 的
  `ObjectContext::connect` 在回调内重建接收方所在窗口的 `SingletonRegistry::Scope`。
- **工作线程靠任务携带上下文**：`src/libs/Tasking/Task.h:112` 与 `:134` 在任务执行前后重建创建者的上下文作用域，
  所以 `GetPronunciationTask` 里的 `SynthrtEngine::instance()` 仍解析到同一个共享引擎。

推论（事实）：既然引擎共享、GUI 线程唯一，**跨窗口的 G2P 并发只可能发生在「GUI 线程 + 若干工作线程」之间**，
典型组合是一个窗口在填词（GUI 线程）、另一个窗口在渲染（工作线程），或两个窗口同时渲染。

## 四、wolf 的并发模型与证据

| 层 | 共享对象 | 安全性来源 | 证据 |
|---|---|---|---|
| 包加载 | `SynthUnit` | 规范要求 load/release 事务串行，synthrt 以 `loadMutex` 强制 | `docs/linguist-implementation-plan.md:311`（D2 条） |
| 会话 | `LinguistSession` 的目录、就绪缓存、负缓存 | 会话自带互斥，锁内只做低开销步骤 | `src/lib/Session/LinguistSession.cpp:552-609`（`acquire`） |
| 执行体 | 每次转换的 `executive` | 池按调用发放**独占**执行体，非空闲时在锁外新建 | `src/lib/Session/LinguistSession.cpp:588-608` |
| 进度查询 | `probe()` | 不创建对象、与转换并行 | `docs/linguist-session.md:513` |
| 进程级单例 | `ResourceCache` | 自身 `shared_mutex` 分读写锁 | `src/lib/Support/ResourceCache.cpp:92`、`src/lib/Support/ResourceCacheImpl.h:54` |
| 进程级单例 | pinyin 引擎注册表 | 自带锁（A78 明确列出） | `docs/linguist-decisions.md:1706-1710` |
| Lua 解释器 | 无共享 | 每个沙箱实例 `luaL_newstate()` | `src/plugins/inferenceinterpreters/lua/LuaSandbox.cpp:314` |

两条设计决定构成结论的直接依据（事实）：

- **A78**：一个 unit 可承载多个会话，会话之间除框架加锁的 `SynthUnit` 与两个自行加锁的进程级单例之外**没有共享可变状态**，
  并且「两个会话并发转换的结果互不干扰」由 `test_LinguistSession_TwoSessionsShareOneUnit` 固定
  （`docs/linguist-decisions.md:1702-1712`）。
- **并行是设计的意图而非容忍**：语言域的并行发生在执行体构建与转换层，`warm()` 线程安全，宿主可以自行并行调用
  （`docs/linguist-implementation-plan.md:311`）。并发行为经 TSan 验证：8 线程各 60 轮转换，其间 200 次 `refresh()`
  与 2000 次 `probe()`，无报告（`docs/linguist-decisions.md:1354`、`docs/linguist-session.md:513`）。

## 五、与上游旧实现的差异（为什么那层互斥现在多余）

上游在 `origin/main` 的 `SynthrtEngine::convertG2p` 里加了进程级 `static std::mutex`，理由是
「The process-wide G2P plugins reuse mutable buffers across documents and render jobs」。
那条理由针对的是**旧 dsinfer 插件层**：插件实例在进程内共享，转换会写同一份缓冲区。

迁移到 spec 2.4 之后，调用链是 `SynthrtEngine::convert` → `LanguageBridge::convert`
（`src/libs/SynthrtEngine/LanguageBridge.cpp:174-200`）→ `wolf::LinguistSession::convert`
（`src/lib/Session/LinguistSession.cpp:795`）→ 独占的 `executive->start(...)`。
每次并发调用拿到的是**不同的执行体**，各自持有自己的词典与模型会话，不存在共享缓冲区。
`LanguageBridge` 在转换路径上只短暂持锁读取取消令牌（`LanguageBridge.cpp:193-197`），不构成串行点。

因此上游的互斥在本仓已失去对象，保留它只会把并行的填词与渲染串行化。

## 六、三处结构性隐患

**H1 取消令牌曾是引擎级共享的**（已修复，提交 `211ba56f9`）
原实现里 `LanguageBridge` 只有一个 `wolf::CancelToken` 成员，每次 `convert` 复制同一份。
全仓没有取消调用方，因此属潜伏缺陷：一旦接上「取消填词」，会话级令牌会把所有窗口的在飞转换一起停掉。
现在每次转换各自创建令牌（`src/libs/SynthrtEngine/LanguageBridge.cpp:174-200`），成员与配套互斥已删除。

**H2 转换全程持有 lifecycle 共享锁**（事实）
`SynthrtEngine::convert` 在 `shared_lock` 内完成整次转换（`src/libs/SynthrtEngine/SynthrtEngine.cpp:682-694`）。
`refreshVoicebanks(Reload)` 需要唯一锁，因此一次慢转换（首次加载词典与模型可达数秒）会挡住包刷新。
多窗口下并发转换越多，刷新等待越久。
建议：锁内只做指针快照与引用计数，转换在锁外进行（需要 `LanguageBridge` 的生命周期保证，属独立设计）。

**H3 执行体没有并发上限**（推断）
池在无空闲执行体时于锁外新建（`src/lib/Session/LinguistSession.cpp:588-608`），
因此 N 路并发转换会短暂存在 N 个执行体，每个都持有词典与模型会话，转换结束后才回到池中。
两个窗口同时渲染会增加峰值内存。当前没有上限，也没有观测入口。
建议：先加计数日志或指标观察峰值，再决定是否用信号量限流。

## 七、决策台账

| 编号 | 决策 | 选项 | 推荐 | 依据 |
|---|---|---|---|---|
| D1 | 是否保留进程级转换互斥 | A 移除 B 保留 | **A（已实施 `211ba56f9`）** | §五：独占执行体使互斥失去对象，且串行化两个窗口的 G2P |
| D2 | 是否引入并发上限 | A 暂不引入 B 立即限流 | **A** | §六 H3：先观测再决定，避免无数据调参 |
| D3 | 取消令牌粒度 | A 按调用 B 保持引擎级 | **A（已实施 `211ba56f9`）** | §六 H1：引擎级令牌在多窗口下会误伤其它窗口 |
| D4 | 转换期锁粒度 | A 保持全程持锁 B 快照保活 | **B（单独立项）** | §六 H2：改动涉及 `LanguageBridge` 生命周期，不宜混在本次合并 |

## 八、验证方案

1. **并发回归已有载体**：`ApplicationWorkflowTests::builtInG2pKeepsConcurrentLyricsAligned`
   （`src/tests/TestApplicationWorkflows/tst_clip_inference.cpp:975`）让两个线程同时转换同一歌手的正序与逆序词组，
   断言结果逐词对齐、发音不互相污染、工程快照与撤销栈不变。移除 D1 的互斥后，这条用例才真正覆盖并发。
2. **补充用例**：两个不同窗口上下文的引擎句柄（同一实例）并发转换不同歌手或不同语言，验证会话池的租约互不干扰。
3. **压力观测**：在 `LinguistSession` 的 `build`/`giveBack` 上临时计数，记录两窗口同时渲染时的执行体峰值，作为 D2 的输入数据。
4. **门禁**：本机 Debug preset 全量 `ctest` 25/25 通过（本仓当前基线），并发用例在移除互斥后必须保持全绿。

## 九、未证实项

- `PinyinEngineRegistry` 的具体实现位置：A78 称其为进程级单例且自带锁，但 wolf 源码树内未找到同名文件，
  仅在 `docs/linguist-decisions.md` 中见到该说法。按「文档声称」记录，未在代码中核实。
- 上游 `convertG2p` 的互斥是否还有本仓未覆盖的第三种共享状态：目前只核对了插件层，
  若 synthrt 的 `SynthrtUnit` 在某些路径上共享语言资源缓存，需要另行核对（本轮未查）。
