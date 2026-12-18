# spec 2.4 接入状态

编辑器通过 synthrt 加载 spec 2.4 包，使用 dsinfer 执行合成，使用 wolf 处理语言，
使用 otter 执行音高和音符提取。声库需直接提供符合新版契约的声明。

## 1. 端口与依赖

依赖入口是 [vcpkg manifest](../../scripts/vcpkg-manifest/vcpkg.json)。
本仓的 `scripts/vcpkg-ports` 优先于项目补丁端口和共享 overlay，
确保编辑器使用同一套 synthrt、wolf 与 otter。

| 端口 | 职责 |
| --- | --- |
| synthrt | 包加载与贡献系统，ONNX feature 同时提供 dsinfer 和驱动 |
| synthrt-dsinfer 所需的 qmsetup | 1.1.3.0 起才按 `<name>-config.cmake` 小写命名导出包配置 |
| stdcorelib、stdcorelib-plugin | synthrt 主线的运行时与插件加载依赖 |
| wolf | 语言解释器与 linguist provider |
| otter | 音高、音符等分析器解释器 |
| cpp-pinyin2 | wolf 拼音插件使用的 2.x 实现 |
| wolf-lang-packages | 下载并安装所选语言资源及其依赖 |

具体提交、features 和资源摘要分别以各端口的 `portfile.cmake`、`vcpkg.json`、
`assets.cmake` 为准。依赖安装目录是 `vcpkg/installed`，与 presets 保持一致。
otter 固定版本已包含 macOS 管道修复，端口不再应用本地管道补丁。

vcpkg 安装树里每个库把插件放在自己旁边，路径是
`lib/<install-name>/plugins/<category>/<bundle>`（Debug 为 `debug/lib/...`），
所以 CMake 侧的插件源目录按库目录名取，而不是旧版的 `lib/plugins/<name>/<category>`。
编辑器自身的部署布局仍是 [DeployLayout.h](../../src/libs/SynthrtEngine/DeployLayout.h)
定义的 `plugins/dsinfer|wolf|otter`，两者不要混为一谈。

## 2. 模型包与资源

wolf 二进制插件和语言资源是两种交付物。语言包由 vcpkg 安装，构建时部署到
插件根下的 `wolf/packages`。来源依次为 `LITE_WOLF_LANG_PACKAGES`、
`WOLF_LANG_PACKAGES_SOURCE` 环境变量及已安装的数据端口。
同级 wolf 开发目录仅在 `LITE_WOLF_LANG_PACKAGES_SIBLING_FALLBACK=ON` 时作为兜底。

otter 端口不包含分析器模型权重。用户需安装 otter 提供的模型包，然后在设置中选择
音符或音高分析器。分析器使用包贡献引用，模型路径由包声明提供。

部署路径由 [DeployLayout.h](../../src/libs/SynthrtEngine/DeployLayout.h) 统一定义。
构建和安装负责携带插件、ONNX Runtime 与语言资源，不能以“可执行文件已生成”代替部署检查。

## 3. 运行时契约

- 歌手由包 ID、包版本和贡献 ID 共同标识。扫描结果保留包信息、语言与声线能力。
- 合成流水线持有包句柄，任务通过对应阶段的 executive 执行。
- wolf 负责歌词、发音、音素与起音转换。宿主先检查语言可达深度，再申请所需结果。
- 音高和音符提取通过 otter 分析器执行，音频解码、切片与工程时间换算由宿主处理。
- 刷新声库时建立新的运行单元，并使旧模型缓存失效。已经开始的任务保有其引用的资源。
- 加载失败的声库和不可用语言向用户显示原因，不能被当作可合成资源。

模块分工与行为约束见 [接入指南](../guides/synthrt-wolf-otter-integration.md)。

## 4. 验证入口

CI 使用 [voicebank-fixture.zip](../../src/tests/resources/voicebank-fixture.zip)。
这是符合 spec 2.4 的确定性假声库，包含可执行 ONNX 图和中英文语言资源。
测试直接解压并加载它，不经过声库转换器。

[资源测试](../../src/tests/TestModelResources/CMakeLists.txt)覆盖加载、G2P、合成、故障恢复与导出。
真实声库审计通过 `LITE_AUDIT_VOICEBANK` 和 `LITE_AUDIT_LANGUAGE_PACKAGES` 配置，
真实提取模型通过 `LITE_OTTER_FIXTURES` 配置。未提供外部资源时仅跳过对应可选用例。
具体步骤见 [验证指南](../synthrt/developer-repro.md)。

本地验收环境为 Visual Studio 2026 x64 加 Qt 6.12.1（`msvc2022_64`）。
Debug preset 下 `ctest` 的 26 个测试项全部通过。`TestNativeDesktop` 依赖真实窗口焦点，
桌面焦点被其他程序占用时可能偶发 `qWaitForWindowFocused` 超时，单独复跑可通过。

## 5. 当前边界

- 声库加载成功只证明声明和依赖可用，模型是否可执行仍需推理验证。
- 声库的 `defaultLyric` 声明已读取为语言元数据，并通过 `SingerInfo::defaultLyricForLanguage`
  暴露。新音符的默认歌词仍按用户设置、内置语言默认值、`la` 的顺序选择，尚未把声库声明
  接入新音符默认值。
- SP、AP 与声库声明的保留音素参与宿主处理。宿主没有为“额外注入保留标记”提供用户设置。
- CoreML 名称可被识别，但当前编辑器构建不提供对应运行时或设置入口。
- 声库的 `languages`、`defaultLanguage` 与 `reservedPhonemes` 已按新契约从声明根部搬到
  歌手的 `exports`，测试夹具与 doctored 包都同步到该位置。仍写在根部的包会在加载期被拒。
- “语言 role 指向非 linguist 模块时整包必须被拒”这条用例已从 lite 测试中移除：该路径会让
  synthrt 的回滚在关闭未激活（`Prepared`）的导入绑定时触发
  `assert(m_state == State::Active)`，Debug 构型下整个测试进程中止。synthrt 侧已在
  [diffscope/synthrt#10](https://github.com/diffscope/synthrt/pull/10) 中修复卸载编排，
  只关闭已激活的绑定，当前 lite 端口固定的提交已包含该修复。
  该 PR 尚未合并到上游 `main`，被移除的用例也尚未恢复。

## 6. 与主线合并后的状态

当前分支已合并最新 `origin/main`（合并提交 `f73d529f9`，基线 `f25241957`）。主线仍停留在旧
dsinfer 架构，合并冲突按两条规则处理：同一职责被两侧各自重写的取迁移侧（`SynthrtEngine`、
`PackageManager`），两侧各自新增的取并集。

合并后补齐的贯通点：

- `src/libs/PackageManager/PackageManager.cpp` 把包扫描得到的路由集合写入 `SingerInfo`，
  语言选择框与歌词语言上下文才拿得到可转换语言。
- `src/app/Automation/Public/PublicAutomationRegistry.cpp` 的 `voices.describe` 让
  `g2p_ready` 以已存投影为准，只在没有投影时才查引擎路由。
- `src/app/Modules/FillLyric/configs/tagger/cmn.json` 的拼音规则改为由 wolf-lang-cmn 路由
  音节表派生的闭集，拉丁输入在 cmn 可路由时按拼音解析，不再被 eng 的拉丁规则先命中，也不
  再把过宽的拉丁串误判为拼音。

本地验收（Visual Studio 2026 x64、Qt 6.12.1、Debug preset）：`ctest` 的 26 个测试项全部通过。
`TestApplicationGui` 在离屏平台下有四个依赖真实窗口或焦点的用例用 `QSKIP` 跳过，真实窗口
平台下照常执行。

`ctest` 按 `cmake/LiteBuildApi.cmake` 的约定给未标 `NATIVE_GUI` 的 GUI 用例设
`QT_QPA_PLATFORM=offscreen`。离屏平台没有真实窗口系统，菜单项点选、内联编辑与歌词输入框
焦点这类交互无法完成。依赖这些交互的四个用例在离屏下用 `QSKIP` 明确跳过，各自写明需要的
窗口条件，改用真实窗口平台运行时照常执行。`TestNativeDesktop` 不在离屏平台运行，依赖真实
窗口焦点，桌面焦点被占用时可能偶发超时，单独复跑可通过。
