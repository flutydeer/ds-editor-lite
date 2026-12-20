# 声线混合编辑器与对话框

轨道或剪辑的歌手菜单用于选择声线、套用固定混合预设或打开配置对话框。剪辑的参数编辑器用于在时间轴上调整动态混合权重。

## 参数编辑器的职责

[ParamEditorItem](../../src/app/UI/Views/ClipEditor/ParamEditor/ParamEditorItem.cpp) 维护视口、时间轴和播放头，将指针、按键、上下文菜单和编辑中断转发给当前的 [ParamEditorTarget](../../src/app/UI/Views/ClipEditor/ParamEditor/ParamEditorTarget.h)。更换前景参数时，先清除原目标的悬停提示并丢弃未完成的编辑。

| 编辑目标 | 显示与交互 |
| --- | --- |
| [ParamCurveEditor](../../src/app/UI/Views/ClipEditor/ParamEditor/ParamCurveEditor.cpp) | 管理前景和背景的单值曲线，支持手绘和锚点编辑。切换到声线混合时清空前景曲线，仍可绘制背景曲线。 |
| [SpeakerMixEditorView](../../src/app/UI/Views/ClipEditor/ParamEditor/SpeakerMixEditorView.cpp) | 在相同的时间轴上绘制各声线的堆叠面积图，处理关键帧选择、分割点拖动和提交。 |

## 混合数据

[SpeakerMixData](../../src/libs/ProjectModel/AppModel/SpeakerMixData.h) 中的 `sources` 决定声线顺序。`fixedWeights` 表示固定比例，`dynamicKeyframes` 按剪辑内的 tick 排列。对于 N 个声线，每组权重只存前 N − 1 个，最后一个权重等于 1 减去前面各项之和。完整权重均非负，总和为 1。

[权重插值与规范化](../../src/libs/ProjectModel/AppModel/SpeakerMixData.cpp) 在相邻关键帧之间做线性插值，超出范围时沿用最近的端点。每个关键帧有 N − 1 个分割点，表示相邻声线之间的累计权重边界。例如三个声线对应两个分割点。增删操作以整帧为单位。

### 启用、旁路与停止

[参数视图](../../src/app/UI/Views/ClipEditor/ParamEditor/ParamEditorView.cpp) 根据剪辑的声线来源、混合模式和关键帧状态更新工具栏与空状态提示。

| 状态 | 生效的权重 | 编辑行为 |
| --- | --- | --- |
| `Single` | 单个声线 | 配置至少两个声线的固定混合后才能启用动态混合。 |
| `FixedMix` | 固定比例 | 首次启用时，使用固定权重在剪辑内 tick 0 创建首帧。若剪辑跟随轨道，先将轨道配置复制到剪辑并停止跟随。 |
| `DynamicMix` 且 `dynamicBypassed` 为假 | 关键帧插值 | 支持编辑关键帧。旁路时保留关键帧。 |
| `DynamicMix` 且 `dynamicBypassed` 为真 | 固定比例 | 关键帧仍可编辑。恢复时清除旁路标记，使用当前关键帧。 |

确认停止动态混合后，清空关键帧，清除旁路标记并回到剪辑自己的固定混合。若缺少可用的固定权重，则沿用第一帧的权重。确认期间若切换了剪辑、工程或混合配置，不把旧操作应用到新目标。

### 绘制和命中

- 视图按当前界面语言解析声线显示名，取不到名称时使用声线 ID。[声线配色](../../src/app/UI/Utils/SpeakerMixColorResolver.cpp) 优先采用歌手声线列表中的顺序，找不到对应声线时回退到混合来源的下标。颜色由界面计算。
- 每个可见横坐标对应一组权重，从底部开始依次堆叠并用半透明颜色填充。最后一帧的权重保持到视口右边缘。
- 分割点重叠时，优先命中时间靠后的关键帧，同一帧内优先命中下标较大的分割点。拖动开始时还会依据移动方向区分重叠的边界，使靠近顶部或底部的分割点可以移回图内。
- 悬停和拖动时在指针上方显示各声线的名称与权重百分比，详见[触摸与笔输入](touch-and-pen-input-design.md)。选中点使用 `speakerMix.plot.selectedDot`，区间选择框使用 `speakerMix.plot.selectionFill` 和 `speakerMix.plot.selectionBorder`。

### 关键帧操作

| 操作 | 结果 |
| --- | --- |
| 双击空白区域 | 在对应 tick 添加关键帧，初值取当前位置的插值。 |
| 单击分割点 | 选中对应的关键帧和分割点。 |
| 在空白区域拖动 | 选择水平区间内的关键帧，纵向位置不影响选择。 |
| 水平拖动关键帧线 | 在相邻关键帧之间移动，不能越过相邻帧。tick 0 的初始帧位置固定。 |
| 上下拖动分割点 | 在相邻边界之间调整两侧声线的比例，其他声线权重保持不变。初始帧也可调整比例。 |
| 按住 Alt 上下拖动 | 分别按比例缩放分割点两侧的声线权重。 |
| 按 Delete 或使用右键菜单删除 | 删除选中的关键帧，保留 tick 0 的初始帧。 |
| 使用工具栏的上一帧或下一帧 | 以播放头所在的剪辑内位置查询关键帧，换算为工程 tick 后居中视口并移动播放头。 |

## 固定混合与预设

[SpeakerMixForm.qml](../../src/app/UI/Dialogs/SpeakerMix/SpeakerMixForm.qml) 呈现预设选择、来源标签、来源列表和比例条。[SpeakerMixDialog](../../src/app/UI/Dialogs/SpeakerMix/SpeakerMixDialog.cpp) 管理预设和对话框结果。保存、初始化和删除时，提示窗口归属于当前混合对话框。

- 标签按声线 ID 选择来源。`SpeakerMixList` 维护顺序和权重，`SpeakerMixRow.qml` 显示每一行。
- `ReorderGrip` 和 `RowReorder` 处理抓取、预览、插入位置与滚动。提交时来源与对应权重一起移动，取消时保留原顺序。
- `SpeakerMixBar` 允许拖动分割点修改比例。确认时输出固定混合数据，取消时保留原工程设置。

### 预设菜单

```text
Luna
Azure
Umbra
────────────
Luna + Azure 50/50
Bright Blend
Soft Verse Mix
────────────
新建混合预设...
管理混合预设...
```

选择单个声线进入 `Single`。选择预设会把来源和固定权重复制到目标，进入 `FixedMix`。新建或管理预设时，可选声线来自当前歌手的 `SingerInfo::speakers()`。

[预设库](../../src/app/Model/SpeakerMixPreset/SpeakerMixPresetStore.cpp) 按 `packageId`、`singerId` 和 `packageVersion` 精确匹配。版本变化后，旧预设保留在原版本下。预设只保存来源及固定权重，动态关键帧属于剪辑。

[应用或替换混合配置](../../src/app/Controller/Actions/AppModel/SpeakerMix/) 支持撤销和重做。[工程转换器](../../src/libs/ProjectConverters/DspxProjectConverter.cpp) 保存轨道或剪辑展开后的混合数据，以及来源预设的 ID、名称和修改标记。预设库独立于工程，修改预设不会自动改写已经套用的混合。
