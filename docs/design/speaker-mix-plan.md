# 声线混合的数据与推理

声线混合用于同一歌手模型内多个声线的组合。选择声线、调整固定比例和编辑动态关键帧的操作见[声线混合编辑器与对话框](speaker-mix-editor.md)。

## 三种 clip 声源模式

- `Single`：当前单歌手/单 speaker 行为，保持兼容。
- `Fixed Mix`：同一歌手模型内多个 speaker 的固定比例混合，可保存为本地用户预设。
- `Dynamic Mix`：同一组 speaker 的比例随时间变化（SpeakerMixEditorView 关键帧编辑）。

推理链路已全通：Duration 阶段使用静态基座 speaker mix；Pitch / Variance / Acoustic 阶段使用当前 piece 时间范围采样后的 speaker mix。

## 数据模型

[SpeakerMixModel::SpeakerMixData](../../src/libs/ProjectModel/AppModel/SpeakerMixData.h) 在轨道或剪辑的声源上下文中保存混合配置。`mode` 表示声源模式，`dynamicBypassed` 控制动态混合的旁路状态。剪辑通过 `voiceContextChanged` 通知编辑器重新读取配置。

- `sources` 记录有序的声线来源。调整固定混合的来源时，对应权重随声线一起移动。增删来源后，完整权重非负且总和为 1。
- `fixedWeights` 和每个动态关键帧的 `weights` 使用相同的存储规则。N 个来源只存前 N − 1 个权重，最后一个由总和约束推导。
- 启用动态混合时，首帧继承固定比例。后续通过关键帧编辑权重，来源列表锁定。旁路保留动态模式和关键帧，推理使用固定比例。停止动态混合才会清空关键帧并返回固定模式。
- `SpeakerMixColorResolver` 在界面层派生声线颜色，固定混合对话框、工具栏和动态混合图共用相同的映射。

## DSPX 序列化策略

- `Single`：沿用当前一个 `SingleSinger`。
- `Fixed Mix` / `Dynamic Mix`：**暂不写 opendspx 官方 mix 结构**，官方 `sources` 仍写一个 `SingleSinger` 作为兼容 fallback。
- DS workspace 保存完整 `SpeakerMixData`（speakerId、显示名、固定权重、动态关键帧）。
- 读取优先恢复 DS workspace；无 DS workspace 的旧工程按 `Single` 打开。
- opendspx 官方结构的 `MixedSinger` / `Sources::mix` 后续只在 converter 层评估，**不反向影响 AppModel 语义**。

## 预设

[预设库](../../src/app/Model/SpeakerMixPreset/SpeakerMixPresetStore.cpp) 保存同一歌手版本下的声线列表和固定比例。预设按包 ID、歌手 ID 和包版本匹配，更新包后旧版本预设仍保留。

向轨道或剪辑应用预设时，复制来源和权重并进入固定模式。工程保存展开后的混合数据，同时记录 `sourcePresetId`、`sourcePresetName` 和 `sourcePresetDirty`。编辑混合只更新工程中的配置与修改标记，显式保存预设时才会更新预设库。

## 推理接入

- Duration 使用 `effectiveSpeakerMixForFixedInference()` 静态 fallback，不做动态采样（避免 duration 前无法获得实际音素范围的蛋鸡问题）。
- `InferSpeakerMixModel::effectiveSpeakerMixFromData()` 在 Dynamic Active 时按 piece tick 范围采样 keyframes，输出等长权重。
- Dynamic Bypassed / Stop Dynamic 后使用 `fixedWeights`。
- timing 不足、动态数据无效或 speaker source 无效时降级到 Fixed Mix / Single fallback。
- `InferenceApplyGate` 使用 piece 上的 speaker mix signature，避免动态 mix 的异步推理结果误应用。
- dsinfer speaker mix 比例按 `0.0~1.0` 处理。

## 声源继承和编辑入口

剪辑跟随轨道时，同时继承歌手、声线与混合数据。编辑剪辑自己的混合配置或启用动态混合时，先复制当前生效的声源上下文，再退出跟随。

参数页使用 `ParamInfo::SpeakerMix` 选择声线混合目标。启用动态混合后，工具栏提供旁路、恢复和停止命令。打开固定混合配置对话框时，按已保存的来源顺序恢复列表，优先使用固定比例。

## Action 与 Undo 约定

- 底层 undo 快照统一收敛到两个 action：`SetClipVoiceContextAction`（保存 `useTrackVoiceContext + ownSinger + ownSpeaker + ownMix` 快照）和 `SetTrackVoiceContextAction`（保存 `singer + speaker + mix` 快照），只负责快照与 execute/undo。
- `SpeakerMixActions` 保留为**语义工厂层**：`applyClipSpeakerMixPreset` / `enableClipDynamicSpeakerMix` / `applyTrackSpeakerMixPreset` / `replaceSpeakerMix` / `replaceTrackSpeakerMix` / `selectTrackSingleSpeaker` 等工厂方法名表达业务语义，**不要删除或合并名称**——消重的只是底层 undo 逻辑，不是 UI 层语义。
- Track 歌手/说话人下拉框选择单 speaker 必须走 `SetTrackVoiceContextAction`（进 history），不得直接调 `Track::setSingerAndSpeakerInfo()` 绕过 undo 栈（否则"选 mix 预设 → 开启动态混合 → 换 speaker → 撤销"会跳过 track 单 speaker 选择导致非法状态）。
- `preservePresetSourceAsDirty` 逻辑集中实现，不要在 clip/track action 内复制。

## 验证与后续工作

[声线混合测试](../../src/tests/TestVoiceAndInference/tst_speaker_mix.cpp) 检查权重换算、插值、规范化、旁路和推理采样。界面操作及其与工程的联动见[混合对话框测试](../../src/tests/TestApplicationGui/tst_speaker_mix.cpp)与[关键帧测试](../../src/tests/TestApplicationGui/tst_dynamic_mix.cpp)。

- [ ] Bypass 当前是文字按钮 + 轻量状态提示；后续可参考 DAW 的 automation/plugin bypass 样式设计更明确的旁路视觉语言。
- [ ] preset 管理功能完整但操作偏重，后续讨论是否简化（更轻量的保存/覆盖/删除流程）。
- [ ] 动态推理当前以 piece 范围采样为主，不做音符/音素级动态规划（更细粒度后续再评估）。
- [ ] `MixedSinger` / `Sources::mix` 官方结构导入暂缓，确认 opendspx 官方表达后只调整 converter。

## 相关实现

- [剪辑声源上下文](../../src/libs/ProjectModel/AppModel/SingingClip.h)和[声线混合操作](../../src/app/Controller/Actions/AppModel/SpeakerMix/SpeakerMixActions.cpp)
- [推理采样与签名](../../src/libs/ProjectModel/InferenceData/InferSpeakerMix.cpp)
- [轨道声源选择](../../src/app/UI/Views/TrackEditor/TrackControlView.cpp)与[剪辑工具栏](../../src/app/UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.cpp)
