# 二期公共 MCP 工具矩阵

## 1. 冻结口径

二期工具面按业务域组织。Editor 提供 **179** 个公共工具，DS Connector Lite 提供 **6** 个桥接工具，合计 **185** 个。MCP tool name 是跨 Contract、Registry、Editor 与 Connector 的稳定身份，不使用依赖表内顺序的编号。

Editor 和 Connector 各自公布全局 [`toolset_version`](../../../src/libs/AutomationWire/PublicToolContract.h)。
同名类型化工具要求双方的全局版本分别满足对方声明的
[`minimum_toolset_version`](../../../src/libs/AutomationWire/PublicToolDefinitions.inc)。
Connector 不比较 Schema 子集。泛化调用以 Editor 公布的实际 Schema 为准。

从工具集 v4 起，带文档版本条件的操作统一用 `base_revision`，值取自读取目标时返回的
`document.revision`。0 是有效版本。版本冲突返回 `revision_conflict`、`base_revision`
和 `actual_revision`。重试前核对目标及相关输入，避免用新版本号覆盖期间的编辑。
同一幂等键重放时须保留首次请求的版本和参数。并发请求和冲突处理见[文档编辑与并发](../concurrency.md)。

建议同时升级 Editor 和 DS Connector Lite。遇到 `contract_incompatible` 时，旧版 Connector
可通过 `editor.tools.search` 和 `editor.tools.describe` 读取当前编辑器的实际契约，
再按该契约调用 `editor.tools.invoke`。泛化调用仍受工具暴露范围和编辑器权限限制。

标记说明：

- `Q/S`：同步 Query。
- `C/S`：同步 Command。
- `C/A`：接受后返回任务句柄的异步 Command。
- 控制层级列表示工具契约声明的最低开放层级；L0 是固有层，始终参与发现与执行，不能通过控制层级、Custom 或 Connector exclude 禁用。

矩阵按被查询或修改的主状态所有者归域，不按控制层级分组。编辑工具以可整体 Undo/Redo 的历史记录为原子边界；同类多对象可批量提交，不能共同撤销的属性保持独立。创建输入限制嵌套深度：轨道与歌声剪辑只创建空容器，音符作为叶节点可携带完整初始数据。

## 2. Editor 域汇总

| 域 | 数量 | 核心职责 |
|---|---:|---|
| 应用 | 5 | 产品与构建身份、运行状态、生命周期闭环、文件授权事实 |
| 文档与工程 | 8 | 文档状态与统计、最近项目、生命周期、保存与导入 |
| 格式 | 2 | 格式能力与导入前检查 |
| 轨道 | 13 | 轨道查询、细粒度编辑、颜色与声音 |
| 总线 | 5 | Master 总线查询与细粒度控制 |
| 剪辑 | 15 | 剪辑查询、几何、属性与声音继承 |
| 音频剪辑 | 5 | 音频查询、导入和路径解析 |
| 声库 | 2 | 可用声库发现与描述 |
| Speaker Mix | 13 | 固定/动态混合、关键帧与预设 |
| 音符、歌词、语言、发音与音素 | 20 | 叶节点创建、几何、歌词、语言、发音和音素 |
| 参数曲线与锚点 | 15 | 有界曲线查询、采样变换和显式锚点曲线编辑 |
| 时间线 | 5 | Tempo 与拍号 |
| 历史记录 | 3 | 历史记录状态、Undo、Redo |
| 播放 | 8 | 播放状态、定位与循环 |
| 导出 | 6 | MIDI/音频能力、预览与任务 |
| 提取 | 3 | 音高/MIDI 提取能力与任务 |
| 推理 | 4 | 能力、状态、启动与阶段重置 |
| 异步任务 | 3 | 任务列表、详情与取消 |
| 工作区布局 | 2 | 主编辑面板布局、可见性与焦点归属 |
| 轨道面板 | 7 | 面板状态、视口、选择、焦点与自动翻页 |
| 剪辑编辑器 | 16 | 共享时间视口、钢琴与参数子区域的显示、选择和工具状态 |
| 设置 | 9 | 允许公开的应用设置查询、稀疏更新、候选值与生效状态 |
| 包信息 | 3 | 已安装包查询、详情与异步刷新 |
| 歌词规则 | 7 | splitter/tagger 规则管理与只读流水线测试 |
| **Editor 合计** | **179** | **41 Q/S + 125 C/S + 13 C/A** |

## 3. Editor 公共工具

### 3.1 应用（5）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `application.get_info` | L0 | Q/S | 返回产品名、版本、平台与构建身份 |
| `application.get_status` | L0 | Q/S | Editor 实例、host、control level、工具集版本与当前 document/window 摘要 |
| `application.request_exit` | L0 | C/S | 请求优雅退出；脏工程默认以 `busy` 拒绝，`discard_changes: true` 时无弹窗丢弃改动后退出 |
| `application.request_restart` | L0 | C/S | 请求以当前可执行文件和参数优雅重启；未保存策略与退出相同，不开放任意进程启动 |
| `application.get_file_access` | L2 | Q/S | 返回同时授权读写的 canonical 访问根与按用途区分的会话授权事实 |

两个生命周期工具只接受可选布尔字段 `discard_changes`，默认 `false`；不提供 `force`、
`validate_only` 或幂等键。成功响应先确认请求已接受，再由既有文档工作流完成关闭。公共调用在工程
繁忙或存在未授权丢弃的改动时返回结构化错误，绝不进入 GUI 保存确认；菜单、窗口关闭等 GUI 路径
仍保留原有保存询问。两项均为不可禁用、不可排除的 L0 固有能力，在 Custom 设置页只读展示且开关置灰常开。

### 3.2 文档与工程

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `documents.get` | L1 | Q/S | 文档状态、路径、dirty/savepoint、revision、工程长度及轨道/剪辑分类统计 |
| `documents.list_recent` | L2 | Q/S | 从应用设置列出最近项目的路径、文件名与当前存在状态 |
| `documents.new` | L2 | C/S | 未保存策略、模板与原子文档换代 |
| `documents.open` | L2 | C/A | 受控读路径、已验证输入快照、格式选项与异步换代 |
| `documents.close` | L2 | C/S | 指定 `document_id` 和 `base_revision`。有改动时须先保存或显式传 `discard_changes: true`。返回 `closed_document_id`，最后一个工程关闭后 `current` 给出新空白工程的版本 |
| `documents.save` | L2 | C/S | 保存到当前路径。可用 `base_path` 锁定已读取的保存路径并允许跨过纯预测写回。默认遇外部修改、替换或删除返回 `overwrite_denied`。`overwrite_policy=reject` 禁止覆盖现有文件，`overwrite` 接受本次调用看到的磁盘版本 |
| `documents.save_as` | L2 | C/S | 指定获授权的路径和 `overwrite_policy`。保存与另存为均拒绝占用其他文档的路径，发布前检测到新变化时即使指定 `overwrite` 也返回 `overwrite_denied`。成功后更新路径和保存点 |
| `documents.import` | L2 | C/A | 单文件导入计划、已验证输入快照、格式选项与任务写回 |
| `documents.import_batch` | L2 | C/A | 逐项输入快照、失败策略与任务写回 |

工具集 v2 的 `application.get_status` 列出所有打开的工程。GUI 还列出对应的主窗口，分离钢琴窗使用所属工程的窗口身份。在 macOS 界面中关闭最后一个工程窗后，`documents` 和 `windows` 都为空数组，Connector 仍可连接。Headless 始终返回 `windows: []`。

`documents.new/open` 省略 `current_document_id` 或传 `null` 会新建独立工程，在 GUI 中会为它开窗。替换已有工程须传入它的 ID，可同时传入 `base_revision`。已加载的路径会复用已有工程，正在加载的路径会复用打开任务。请求被拒绝、打开失败或取消时，编辑器会收回本次新建且仍为空闲、未改动的临时工程及其窗口。若用户已编辑该工程，则予以保留。

目标工程正在等待填词、文件选择等交互完成时，关闭或替换该工程会返回 `busy`。关闭相应对话框后可重试，其他工程仍可独立操作。

收到 `documents.open` 的 `task_id` 后，保存它及同一响应中的 `document.document_id`。显式替换时若 `document` 为 `null`，使用请求中的 `current_document_id`。轮询 `tasks.get` 时设置 `scope` 为 `document`，始终传入保存的 `document_id` 和 `task_id`。任务快照的 `document` 在成功前可能为 `null`。成功后以 `result.current` 作为后续操作的工程版本，工程 ID 可能已变更。

`documents.new` 直接返回 `current`。新开窗口时 `previous` 为 `null`。严格校验输出的客户端应刷新 `tools/list` 或 Native OpenRPC 的 Schema。使用 v1 固定契约的 Connector 可通过 `editor.tools.describe` 和 `editor.tools.invoke` 使用编辑器公布的实际契约。原先省略目标来替换工程的脚本需先从状态列表取得工程 ID。

`documents.new` 和 `documents.open` 在 v2 中使用可选布尔参数 `discard_changes`，默认值为 `false`。替换有未保存改动的工程须显式传 `true`。新开窗口时会忽略该参数，已有工程的改动会保留。迁移 v1 脚本时，将 `unsaved_policy: "discard"` 改为 `discard_changes: true`，将 `unsaved_policy: "reject"` 改为 `discard_changes: false` 或省略该参数。

### 3.3 格式（2）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `formats.list` | L2 | Q/S | 格式、扩展名、用途、可用性与 option Schema |
| `formats.inspect` | L2 | Q/S | 64 MiB 内的有界快照、格式、来源、诊断与稳定 plan digest |

### 3.4 轨道（13）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `tracks.list` | L1 | Q/S | 有序轨道列表与分页 |
| `tracks.get` | L1 | Q/S | 单轨属性、对象统计、自有/有效声音及默认语言上下文 |
| `tracks.insert` | L1 | C/S | 只创建可指定标题/颜色的空轨道；显式索引与 client reference |
| `tracks.remove` | L1 | C/S | 批量 ID、完整预检与单条历史记录 |
| `tracks.move` | L1 | C/S | 显式目标索引与稳定顺序 |
| `tracks.rename` | L1 | C/S | 名称单字段命令 |
| `tracks.set_color` | L1 | C/S | 调色板索引边界 |
| `tracks.set_gain` | L1 | C/S | 增益单字段命令 |
| `tracks.set_pan` | L1 | C/S | 声像范围与单字段命令 |
| `tracks.set_mute` | L1 | C/S | 静音单字段命令 |
| `tracks.set_solo` | L1 | C/S | 独奏单字段命令 |
| `tracks.set_voice` | L1 | C/S | 稳定 singer 引用；speaker 可空，多个 speaker 时显式选择 |
| `tracks.clear_voice` | L1 | C/S | 清除轨道声音上下文 |

### 3.5 总线（5）

总线域在 descriptor 中使用 category `bus`，公开 operation ID 保持 `master.*`。

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `master.get` | L1 | Q/S | Master gain/pan/mute/solo 与电平相关可用状态 |
| `master.set_gain` | L1 | C/S | Master 增益单字段命令 |
| `master.set_pan` | L1 | C/S | Master 声像单字段命令 |
| `master.set_mute` | L1 | C/S | Master 静音单字段命令 |
| `master.set_solo` | L1 | C/S | Master 独奏单字段命令 |

### 3.6 剪辑（14）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `clips.list` | L1 | Q/S | 按轨道、类型、范围筛选并分页 |
| `clips.get` | L1 | Q/S | 单个剪辑属性、稳定 ID；歌声剪辑同时返回继承、自有与有效声音上下文 |
| `clips.insert` | L1 | C/S | 只创建可指定轨道/位置/长度/名称的空歌声剪辑 |
| `clips.duplicate` | L1 | C/S | 深复制既有剪辑的音符、参数、声音和相对布局；请求不接受对象树 |
| `clips.remove` | L1 | C/S | 批量 ID 与单条历史记录 |
| `clips.move` | L1 | C/S | 逐项目标轨道与起点 |
| `clips.resize_left` | L1 | C/S | 左边界与内容偏移语义 |
| `clips.resize_right` | L1 | C/S | 右边界与最短长度 |
| `clips.rename` | L1 | C/S | 名称单字段命令 |
| `clips.set_gain` | L1 | C/S | 增益单字段命令 |
| `clips.set_mute` | L1 | C/S | 静音单字段命令 |
| `clips.use_track_voice` | L1 | C/S | 恢复轨道声音继承 |
| `clips.set_voice` | L1 | C/S | 设置剪辑自有声音；speaker 可空，多个 speaker 时显式选择 |
| `clips.clear_voice` | L1 | C/S | 清除剪辑自有声音 |

### 3.7 音频剪辑（5）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `audio_clips.get` | L2 | Q/S | 路径状态、候选、hash 与音频元数据 |
| `audio_clips.import` | L2 | C/A | 单文件读授权、解码与剪辑任务；创建前按完整请求幂等去重 |
| `audio_clips.import_batch` | L2 | C/A | 多文件授权、批量上限与失败策略；与单项入口共享 Task 幂等语义 |
| `audio_clips.relocate` | L2 | C/A | 新路径授权、后台单次读取快照/解码/hash 与 Task 最终写回 |
| `audio_clips.confirm_path` | L2 | C/A | 候选路径确认/授权、后台单次读取快照/解码/hash 与 Task 最终写回 |

### 3.8 声库（2）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `voices.list` | L1 | Q/S | 列出包含 package ID、package version 与 singer ID 的完整 SingerRef；`name` 保持语言无关默认文本，`display_name` 按 Editor 当前 UI 语言解析；筛选匹配 ID、默认名称与全部本地化名称，并支持分页 |
| `voices.describe` | L1 | Q/S | 按完整 SingerRef 精确描述特定并存版本；Singer、Speaker 与 Language 均返回默认 `name`、当前 UI 的 `display_name` 和完整 `localized_names`，并包含 G2P、默认值与混合能力 |

声库域只负责列出可用声库和描述特定声库；应用 voice 的命令分别保留在轨道域和剪辑域。L1/L2 的发现、动态候选、设置与回读均使用版本完整的 SingerRef，不依赖 L3 包信息域。
本地化显示只影响展示与名称筛选，不参与 SingerRef、SpeakerRef 或 LanguageSelection 的稳定身份。

### 3.9 Speaker Mix（13）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `speaker_mix.get` | L1 | Q/S | 轨道/剪辑目标的混合、关键帧及来源预设/脏状态快照 |
| `speaker_mix.set_fixed` | L1 | C/S | 固定权重混合与归一化 |
| `speaker_mix.enable_dynamic` | L1 | C/S | 启用动态混合 |
| `speaker_mix.disable_dynamic` | L1 | C/S | 关闭动态混合并保持确定状态 |
| `speaker_mix.set_dynamic_bypass` | L1 | C/S | 动态混合 bypass 单字段命令 |
| `speaker_mix.keyframes.insert` | L1 | C/S | 位置、权重与稳定关键帧 ID |
| `speaker_mix.keyframes.move` | L1 | C/S | 批量稳定 ID 移动 |
| `speaker_mix.keyframes.set_weights` | L1 | C/S | 单关键帧权重替换与归一化 |
| `speaker_mix.keyframes.remove` | L1 | C/S | 批量稳定 ID 删除 |
| `speaker_mix.presets.list` | L2 | Q/S | 列出应用级预设，可按 singer 过滤；不读取或修改文档历史记录 |
| `speaker_mix.presets.save` | L2 | C/S | 新建或按稳定 ID 更新应用级预设，名称冲突时原子失败 |
| `speaker_mix.presets.delete` | L2 | C/S | 删除应用级预设，不改变引用该预设的既有文档混合值 |
| `speaker_mix.presets.apply` | L2 | C/S | 将预设值应用到轨道/剪辑，形成一条文档历史记录并保留来源元数据 |

### 3.10 音符、歌词、语言、发音与音素（20）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `notes.list` | L1 | Q/S | 有序音符快照与分页，可用 `note_ids` 筛选，含生效的音素及名称、边界各自的来源 |
| `notes.search` | L1 | Q/S | 歌词查询、匹配模式与大小写/正则选项 |
| `notes.insert` | L1 | C/S | 叶节点完整初始 draft，不要求 voice context；批量形成一条历史记录 |
| `notes.duplicate` | L1 | C/S | 深复制音符及关联参数；锚点仅在所选范围内有界采样，保持相对布局并整体撤销 |
| `notes.remove` | L1 | C/S | 剪辑归属与批量原子删除 |
| `notes.move` | L1 | C/S | 批量时间/音高增量 |
| `notes.resize_left` | L1 | C/S | 批量左边界调整 |
| `notes.resize_right` | L1 | C/S | 批量右边界调整 |
| `notes.split_at` | L1 | C/S | 显式局部位置与稳定拆分结果 |
| `notes.quantize` | L1 | C/S | 封闭量化值与起点/长度开关 |
| `notes.set_lyric` | L1 | C/S | 已有音符的歌词单字段命令，不与长度等属性捆绑 |
| `notes.patch_lyrics` | L1 | C/S | 按音符 ID 批量修改同一剪辑中的歌词，一次撤销。还需允许 `notes.set_lyric` |
| `notes.set_language` | L1 | C/S | 批量语言与声音能力校验 |
| `notes.set_pronunciation` | L1 | C/S | 发音值与来源 |
| `notes.reset_pronunciation` | L1 | C/S | 恢复自动发音 |
| `notes.set_phonemes` | L1 | C/S | 整列替换手工音素名称、语言和 onset，清除手工边界 |
| `notes.set_phoneme_offsets` | L1 | C/S | 音素边界序列校验 |
| `notes.reset_phoneme_offsets` | L1 | C/S | 重置所选词根，并无弹窗地纳入恢复后会重叠的右邻级联闭包；整体形成一条历史记录 |
| `notes.reset_phonemes` | L1 | C/S | 恢复自动音素与边界 |
| `notes.fill_lyrics` | L1 | C/S | 批量歌词填充与分词/语言选项 |

#### 音素读写

带版本条件的音符写入要求双方工具集至少为 v4。音素字段随 `notes.list` 返回。
前两项共用音素名称输入规则，查询会返回完整的语言和 onset 标记。旧版的封闭 Schema 无法接受
新增字段或提供完整的查询结果。

`notes.insert` 在每个音符的 `phonemes` 中给出音素，省略或传空数组时使用自动音素。
`notes.set_phonemes` 的 `phonemes` 必须非空。以下示例为已有音符替换手工音素。

```json
{
  "document_id": "550e8400-e29b-41d4-a716-446655440000",
  "base_revision": 12,
  "clip_id": 1,
  "note_id": 42,
  "phonemes": [
    {"symbol": "m", "language": "cmn"},
    {"symbol": "a", "language": "cmn", "onset": true},
    {"symbol": "n", "language": "cmn"}
  ]
}
```

- `symbol` 去除首尾空白后必须非空。
- 每项可以指定独立的 `language`。省略时使用音符声明的语言，音符未声明时使用剪辑有效声源的回退语言。
  无法确定语言时须显式指定。写入手工音素不会修改音符级语言。
- 整列省略 `onset` 时，按连续的同语种片段使用声源规则推导。缺少规则或未能得到任何 onset 时，
  需手工标记。只要有一项指定了 `onset`，其余项就默认为 `false`，整列至少有一项为 `true`。

`notes.insert` 还可用 `offset` 初始化边界，单位为相对音符起点的整数毫秒，允许负值。
边界须整列提供且不降序，或整列省略。已有音符通过 `notes.set_phonemes` 替换音素后会清除
手工边界。要重新设置边界，使用返回的新修订号调用 `notes.set_phoneme_offsets`。

`notes.list` 返回当前生效的 `phonemes`，每项包含 `symbol`、`language`、`onset`。
有完整边界时每项还包含 `offset`。音符上的 `phoneme_source` 和 `phoneme_offset_source`
分别说明名称序列和边界的来源，取值为 `original`（自动）、`edited`（手工）或 `none`（无可用结果）。
将查询结果用于 `notes.set_phonemes` 时只传 `symbol`、`language` 和 `onset`。
把自动值显式写回会将其设为手工值。

### 3.11 参数曲线与锚点（15）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `parameters.get_capabilities` | L1 | Q/S | 参数层、范围、步长、曲线与插值能力 |
| `parameters.get` | L1 | Q/S | 按可选半开时间范围和点数上限查询曲线；锚点完整保留，采样曲线确定性降采样并报告原始/返回点数 |
| `parameters.replace` | L1 | C/S | Edited 层的完整曲线替换 |
| `parameters.draw` | L1 | C/S | 局部采样绘制与 merge mode |
| `parameters.erase` | L1 | C/S | 局部区间擦除 |
| `parameters.trace` | L1 | C/S | 按可选区间描摹原始采样曲线，保留原始数据空洞中的编辑值及完整锚点曲线。无原始采样数据时不修改 |
| `parameters.modulate` | L1 | C/S | 固定处理 pitch，不接受 `name`；用已有音符音高与音素时序构建平滑基线并调节音高偏差，无法构建可用基线时返回 `operation_unavailable` |
| `parameters.shape` | L1 | C/S | 相对于所选区间端点连线，在归一化值域中调节参数偏差 |
| `parameters.scale` | L1 | C/S | 在归一化值域中缩放参数值 |
| `parameters.create_anchor_curve` | L1 | C/S | 以至少两个初始锚点显式创建一条不重叠曲线并返回稳定 ID |
| `parameters.insert_anchors` | L1 | C/S | 向显式 `curve_id` 批量插入锚点，不隐式创建或合并曲线 |
| `parameters.move_anchors` | L1 | C/S | 批量稳定 ID 移动位置和值；不得隐式跨曲线合并或制造重叠 |
| `parameters.remove_anchors` | L1 | C/S | 批量稳定 ID 删除 |
| `parameters.set_anchor_interpolation` | L1 | C/S | 批量锚点插值更新 |
| `parameters.merge_anchor_curves` | L1 | C/S | 显式合并 Edited 层内相邻且不重叠的完整锚点曲线 |

参数曲线编辑工具统一只写入 `Edited`，不接受 `layer` 参数；MCP 与无头模式共用此约束。
`parameters.get` 仍通过 `layer` 选择查询层，`parameters.get_capabilities` 的 `layers` 表示可查询层。

`parameters.draw` 的第一个采样点位于 `local_start`，后续每隔 `step` tick 取一点。
起点可以是任意非负整数 tick。DSPX v1 保存自由曲线要求 `step` 为 5。
`parameters.erase` 只擦除剪辑内半开区间 `[local_start, local_end)` 中的采样。

`parameters.trace` 只读取 Original 层的自由采样曲线。省略两个边界时，从每条曲线的首个非负采样点开始描摹。
同时提供两个边界时，按每条曲线与剪辑内半开区间 `[local_start, local_end)` 的交集描摹。
每段从交集起点开始，以 5 tick 为间隔，长度须为 5 tick 的整数倍。起点和终点本身无需是 5 的倍数。
只有一个孤立采样点时，与 GUI 绘制一样不会新建曲线。
已有采样点从 123 tick 开始、间隔为 5 tick 时，可以局部描摹 `[133, 143)`。
若改用 `[135, 145)` 且需要保留两侧的采样点，网格无法对齐，命令返回 `invalid_argument`。

绘制、擦除和描摹保留区间外的采样及完整锚点曲线。描摹还保留原始数据空洞中的编辑值。
若局部编辑无法保留区间外的采样、描摹交集的末尾不足一个完整采样间隔或重采样超限，
命令返回 `invalid_argument`，整次操作不改变文档和历史记录。GUI 中对应的笔画会整笔取消。

调制、整形和缩放复用 GUI 的曲线变换会话，以原始与编辑采样曲线的合并结果为输入，保留锚点曲线。
整形、缩放的 `name` 支持 `energy`、`breathiness`、`voicing`、`tension`、`mouth_opening`。
描摹支持这五种参数及 `pitch`，与 GUI 中具有 Original 曲线的参数范围一致。
三者均接受 `factor`（0～2）、半开区间 `local_start` / `local_end`，以及可选过渡边界
`transition_start` / `transition_end`；调用方可传入任意非负整数 tick。
主区间端点按 GUI 选区规则向上对齐到 5 tick 网格，可选过渡端点取最近的 5 tick 格点。
选择跨越边界时，从左向右取第一个触及的连续采样分段并 clamp 到该段；调制同时遵守推理分段边界。
对齐并 clamp 后的主区间至少包含两个采样点（10 tick）。过渡区间同样 clamp 到该段，
缺省在 5 tick 网格上选取不超过 60 ms 的最宽过渡，因此缺省外端点也落在格点上。
响应的 `resolved_values` 始终返回 `/local_start`、`/local_end`、`/transition_start`、
`/transition_end` 四个实际边界，包括 `changed: false` 的情况。外层区间表示参与处理的范围，
其中每个采样点是否发生变化取决于源曲线和变换；`changed` 表示整体是否产生实际修改。
`factor = 1` 是中性变换，但仍可能将 Original 固化到 Edited，或对源值执行 GUI 的值域归一化；
这些 Edited 层的实际变化仍会创建历史记录。只有最终 Edited 数据不变时才返回 `changed: false`。

### 3.12 时间线（5）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `timeline.get` | L1 | Q/S | Tempo 与拍号的有序快照 |
| `tempos.set` | L1 | C/S | 新增/替换 Tempo 与零点锚规则 |
| `tempos.remove` | L1 | C/S | Tempo 删除与零点锚规则 |
| `time_signatures.set` | L1 | C/S | 新增/替换拍号与 bar 0 规则 |
| `time_signatures.remove` | L1 | C/S | 拍号删除、bar 0 规则与删除后的时间线投影上界 |

### 3.13 历史记录（3）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `history.get_state` | L1 | Q/S | Undo/Redo 名称、能力与 savepoint |
| `history.undo` | L1 | C/S | 显式历史记录导航与 revision |
| `history.redo` | L1 | C/S | 显式历史记录导航与 revision |

### 3.14 播放（8）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `playback.get_state` | L2 | Q/S | 播放状态、位置、循环与当前可播放性 |
| `playback.play` | L2 | C/S | 播放状态转换与能力检查 |
| `playback.pause` | L2 | C/S | 暂停状态转换 |
| `playback.stop` | L2 | C/S | 停止与恢复位置语义 |
| `playback.seek` | L2 | C/S | 设置有限非负播放位置 |
| `playback.set_loop` | L2 | C/S | 设置持久循环区间，形成一条历史记录并递增文档 revision |
| `playback.set_loop_enabled` | L2 | C/S | 设置持久循环开关，形成一条历史记录并递增文档 revision |
| `playback.clear_loop` | L2 | C/S | 清除持久循环状态，形成一条历史记录并递增文档 revision |

`playback.play/pause/stop/seek` 只修改瞬时播放状态，以目标状态/位置为准且可安全重复调用，不使用状态版本；三个循环工具修改工程持久状态，遵守文档 revision 并可由 `history.undo/redo` 整体导航。

### 3.15 导出（6）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `exports.midi.get_capabilities` | L2 | Q/S | MIDI 来源、格式与 option Schema |
| `exports.midi.preview` | L2 | Q/S | 目标计划、诊断与 plan digest |
| `exports.midi.start` | L2 | C/A | 受控写路径、同目录排他发布与任务 |
| `exports.audio.get_capabilities` | L2 | Q/S | 格式、采样率、声道、混音和来源 |
| `exports.audio.preview` | L2 | Q/S | 目标计划与阻断诊断 |
| `exports.audio.start` | L2 | C/A | 暂存渲染、发布前取消/写授权检查与失败清理 |

音频导出使用源工程的音频图。渲染期间源工程保持忙碌，其他工程可独立操作。MIDI 文件导出沿用受理时的模型快照。关闭或替换源工程时，尚未进入文件提交阶段的导出会取消，旧工程 ID 随之失效。

### 3.16 提取（3）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `extract.get_capabilities` | L2 | Q/S | 音频来源、模型、语言、范围与 option Schema |
| `extract.pitch.start` | L2 | C/A | 哈希音频快照、源身份复核、音高提取任务与目标剪辑写回 |
| `extract.midi.start` | L2 | C/A | 哈希音频快照、源身份复核、MIDI 提取任务与目标位置写回 |

### 3.17 推理（4）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `inference.get_capabilities` | L2 | Q/S | scope、stage、provider、device 与 model |
| `inference.get_status` | L2 | Q/S | 各阶段状态、原因与关联任务 |
| `inference.start` | L2 | C/A | 作用域、阶段、执行选项与任务 |
| `inference.reset_stage` | L2 | C/S | 作用域内阶段重置 |

### 3.18 异步任务（3）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `tasks.list` | L2 | Q/S | 按 document/application scope 筛选分页。进度更新不使稳定成员游标失效 |
| `tasks.get` | L2 | Q/S | 按 scope 返回状态、进度、结果、错误与创建者归因。打开任务可按受理时的文档 ID 和任务 ID 查询终态 |
| `tasks.cancel` | L2 | C/S | 按 scope 执行排队、运行、提交点与终态取消语义 |

同一编辑器实例额外保留最近 128 个公开 `documents.open` 任务的终态。工程被替换或临时工程被回收后，仍可按受理时的两个 ID 调用 `tasks.get`。这项保留仅供查询，旧工程 ID 不能用于列举或取消任务。查询须有当前控制层级的授权，`created_by_client_id` 仅标识任务创建者。

### 3.19 工作区布局（2）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `workspace.get_state` | L3 | Q/S | 返回主编辑面板可见性、布局与当前键盘焦点所属面板 |
| `workspace.set_panel_visibility` | L3 | C/S | 稀疏更新轨道面板与剪辑编辑器可见性；至少保留一个主编辑面板 |

### 3.20 轨道面板（7）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `track_panel.get_state` | L3 | Q/S | 返回视口、自动翻页、当前轨道、有序剪辑选择与 primary item |
| `track_panel.set_viewport` | L3 | C/S | 稀疏更新中心 tick、中心轨道索引与横纵缩放 |
| `track_panel.reveal_clips` | L3 | C/S | 完整显示目标轨道或剪辑集合，不修改工程 |
| `track_panel.set_auto_page_turn` | L3 | C/S | 设置轨道面板自动翻页 |
| `track_panel.select_track` | L3 | C/S | 选择或清除当前轨道，并显示、激活轨道面板 |
| `track_panel.select_clips` | L3 | C/S | 原子替换有序剪辑选择与 primary clip，并显示、激活轨道面板 |
| `track_panel.clear_selection` | L3 | C/S | 按 track/clips/all 清除选择，并显示、激活轨道面板 |

### 3.21 剪辑编辑器（16）

钢琴和参数子区域共享时间位置与横向缩放；钢琴另有音高纵向视口，参数另有值域纵向视口。焦点事实与选择归入各自面板/子区域，不建立平行的选择域。GUI Command 不要求文档 revision；显示和激活目标区域是成功条件，键盘焦点只作尽力获取。

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `clip_editor.get_state` | L3 | Q/S | 返回活动剪辑、当前子区域、共享时间视口、自动翻页、钢琴与参数状态 |
| `clip_editor.set_active_clip` | L3 | C/S | 设置活动歌声剪辑，或关闭当前活动剪辑 |
| `clip_editor.set_time_viewport` | L3 | C/S | 稀疏更新钢琴与参数共享的中心 tick 和横向缩放 |
| `clip_editor.set_auto_page_turn` | L3 | C/S | 设置剪辑编辑器自动翻页 |
| `clip_editor.show_region` | L3 | C/S | 显示、展开并激活 piano 或 parameters 子区域 |
| `clip_editor.piano.set_pitch_viewport` | L3 | C/S | 稀疏更新中心音高与纵向缩放 |
| `clip_editor.piano.reveal_notes` | L3 | C/S | 在活动歌声剪辑中完整显示指定音符 |
| `clip_editor.piano.set_edit_mode` | L3 | C/S | 设置钢琴窗受支持的编辑模式 |
| `clip_editor.piano.set_quantize` | L3 | C/S | 稀疏更新量化分度与启用状态 |
| `clip_editor.piano.select_notes` | L3 | C/S | 原子替换有序音符选择与 primary note，并显示、激活钢琴子区域 |
| `clip_editor.piano.clear_selection` | L3 | C/S | 清除活动剪辑音符选择，并显示、激活钢琴子区域 |
| `clip_editor.parameters.set_foreground` | L3 | C/S | 设置前景参数 |
| `clip_editor.parameters.set_background` | L3 | C/S | 设置背景参数或 none |
| `clip_editor.parameters.swap` | L3 | C/S | 原子交换前景与背景；不可交换时不产生部分变化 |
| `clip_editor.parameters.set_tool` | L3 | C/S | 设置绘制、擦除、描摹或锚点等受支持工具 |
| `clip_editor.parameters.set_value_viewport` | L3 | C/S | 稀疏更新归一化值域中心与纵向缩放，不改变共享时间视口 |

### 3.22 设置（9）

设置工具只公开明确允许的应用选项，不公开自动化/MCP 自配置、开发者选项、窗口/动画/触控、文件缓存、MIDI、合成器、G2P 优先级、推理缓存、最近文件清理或未列出的设置。

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `settings.query` | L3 | Q/S | 按可选 domain 返回配置值、生效值、候选/范围、重启要求与不可用原因 |
| `settings.ui_language.update` | L3 | C/S | 稀疏更新 UI 语言并立即应用 |
| `settings.singing.update` | L3 | C/S | 稀疏更新默认歌唱语言及按语言保存的默认歌词 |
| `settings.theme.update` | L3 | C/S | 稀疏更新颜色主题并立即应用 |
| `settings.audio_device.update` | L3 | C/S | 稀疏更新驱动、设备、缓冲、采样率、热插拔、增益与声像；失败回滚且不弹窗 |
| `settings.playback_behavior.update` | L3 | C/S | 稀疏更新播放头停止行为 |
| `settings.compute_device.update` | L3 | C/S | 稀疏更新执行提供程序与 GPU；需要重启时只返回事实 |
| `settings.render.update` | L3 | C/S | 稀疏更新采样步数、深度、Vocoder CPU、自动推理、前瞻与音高平滑 |
| `settings.singer_session_retention.update` | L3 | C/S | 稀疏更新会话容量与空闲释放时间 |

`settings.query` 可返回经访问根投影的 configured/effective 包搜索路径，但 MCP 不提供修改能力。

### 3.23 包信息（3）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `packages.list` | L3 | Q/S | 列出包 ID、版本、默认 `vendor`、当前 UI 的 `display_vendor`、受访问根约束的 canonical path 与含默认/显示名称的声库摘要；筛选匹配包 ID、供应方和声库的全部本地化名称 |
| `packages.describe` | L3 | Q/S | 返回指定包的默认值、当前 UI 显示值及 vendor/description/license 的完整本地化表，并返回声库明细；包模型没有独立可本地化名称，不伪造重复 package ID 的 `name` |
| `packages.refresh` | L3 | C/A | 使用当前 effective 搜索路径后台扫描，完成后原子切换索引；前序提交被拒绝时等待调用重新扫描 |

`packages.refresh` 创建 application-scoped Task；不伪造 `document_id`，也不参与工程 revision 或历史记录。
它不接收路径，仅触发 Editor 按既有应用配置执行常规包扫描；MCP 访问根约束包查询结果中的路径披露，
不重新授权 Editor 的内部资源访问。

### 3.24 歌词规则（7）

| 工具 | 控制层级 | 类型 | 契约要点 |
|---|---|---|---|
| `lyric_rules.list` | L3 | Q/S | 列出内置/自定义 splitter、tagger 的稳定 ID、内容、启用状态与分类顺序 |
| `lyric_rules.create` | L3 | C/S | 创建自定义 splitter 或 tagger，不允许伪造内置规则 |
| `lyric_rules.update` | L3 | C/S | 按稳定 rule ID 稀疏更新自定义规则；内置内容不可修改 |
| `lyric_rules.delete` | L3 | C/S | 删除自定义规则；内置规则不可删除 |
| `lyric_rules.set_enabled` | L3 | C/S | 单独启停内置或自定义规则 |
| `lyric_rules.move` | L3 | C/S | 在 splitter/tagger 各自序列中原子移动规则 |
| `lyric_rules.test` | L3 | Q/S | 对给定文本只读运行 splitter→tagger，返回逐阶段结果 |

## 4. DS Connector Lite 桥接工具（6）

| 工具 | 类型 | 固定职责 |
|---|---|---|
| `connector.get_status` | Q/S | 返回 Connector、Bootstrap、Editor、MCP、工具集兼容和 exposure 的缓存事实 |
| `connector.reconnect` | C/S | 主动刷新 QLocal 观察、上游握手与工具目录，并返回当前状态 |
| `editor.tools.list` | Q/S | 分页列出通过 exposure 的 Editor 实际工具摘要 |
| `editor.tools.search` | Q/S | 按 ID、标题、说明和域搜索实际工具摘要 |
| `editor.tools.describe` | Q/S | 返回目标 Schema、版本、权限、兼容与可用性 |
| `editor.tools.invoke` | 继承目标 | 按 Editor 当前真实 Schema 调用获准目标 |

六个桥接工具在 Connector 进程生命周期内保持固定。Exposure 的同一判定同时约束已知类型化工具，以及 `list/search/describe/invoke` 可观察、可调用的实际 Editor 目标。

## 5. 集合与契约门禁

实现和测试必须证明以下集合恒等式：

```text
Editor PublicToolDefinitions
= Editor Public Registry bindings
= Editor tools/list names
= Connector 构建时已知 Editor 类型化工具 names

Connector bridge definitions
= Connector downstream 固定桥接工具 names

179 + 6 = 185
```

每个 Editor 工具必须具备唯一 operation ID、域、最低控制层级、Query/Command、同步模式、严格
input/output Schema、必要的 `value_sources`、标准 MCP annotations、
`minimum_toolset_version` 和执行 binding。动态候选由 `value_sources` 指向同层级可达的领域查询，
业务调用不自动回查 provider；每次调用在实际 dispatch 前重新执行控制层级/Custom、输入 Schema、File Guard 与
Admission 检查。输出 Schema 由确定性契约测试覆盖，运行时不逐次 assert。
