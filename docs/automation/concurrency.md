# 文档编辑与并发

工具集 v4 的文档写入统一使用 `base_revision`。值取自**读取编辑目标时**的
`document.revision`，同时保留同一响应里的 `document_id`。版本 0 有效。支持版本条件的工具
不接受旧字段。建议一起升级编辑器和 Connector。类型化工具报告 `contract_incompatible` 时，
可通过 `editor.tools.search`、`editor.tools.describe` 查看编辑器的实际契约，再按该契约使用
`editor.tools.invoke`。这些入口遵守相同的访问限制。

## 组织请求

假设 `tracks.list` 返回版本 40，列出轨道 7 和 8。现在要给轨道 7 改名，并把轨道 8 的声像设为 0.25。
两条请求可以分别发送，均使用 40。以下示例为两个独立的原生 JSON-RPC 请求。

```json
{
  "jsonrpc": "2.0", "id": 1, "method": "tracks.rename",
  "params": {
    "document_id": "7e87b8c9-2627-433d-9247-10bb01917831",
    "base_revision": 40, "track_id": 7, "name": "主唱"
  }
}
```

```json
{
  "jsonrpc": "2.0", "id": 2, "method": "tracks.set_pan",
  "params": {
    "document_id": "7e87b8c9-2627-433d-9247-10bb01917831",
    "base_revision": 40, "track_id": 8, "pan": 0.25
  }
}
```

编辑器在主线程逐条校验和提交。每条响应里的 `previous` 和 `current` 是实际提交前后的版本。
即使请求都基于 40，第二次提交也可能从 41 开始。请求按 ID 匹配响应，各自成功或失败。
如果用户已经调整过轨道 8 的声像，第二条请求会被拒绝，第一条仍可生效。

- 独立操作保留各自的读取基准。不要把其他请求返回的较新版本当成本目标的读取版本。
- 有依赖的操作先等前一步成功。创建后用 `created_objects`、`client_ref` 和提交结果定位新对象。
  无变化的提交不会推进版本。预检给出的预测版本不能作为已提交的版本使用。
- 工具只检查自身读写涉及的内容。如果目标值还取决于其他查询，提交前需核对额外输入。
  例如根据整首工程的平衡计算轨道增益时，单轨增益命令无法推断用来计算的其他轨道。

## 哪些操作能沿用较早的版本

| 操作 | 服务端校验范围 |
| --- | --- |
| 轨道、剪辑和总线的独立属性 | 分别校验目标和指定属性。改名与调声像可以共用一次读取。同一字段被改过再改回，旧请求仍会冲突 |
| 循环范围和开关 | 共同保护一份循环设置。瞬时播放、暂停和定位沿用无版本的调用方式 |
| 歌词、语言、普通音符插入 | 保护同一剪辑的音符编辑。手工发音及音素也在保护范围内。仅更新自动预测时允许继续。带自定义音素时长的插入要求精确版本 |
| 发音、音素及其时长 | 还检查同一剪辑的发音、音素和时长预测，保护原始层和手工层之间的依赖。仅更新预测参数曲线时可以继续 |
| 直接修改 Edited 曲线和锚点 | 校验剪辑几何与同一参数的整条编辑层。不同参数可以共享基准。同一参数的不同区间仍会冲突 |
| 音高和 MIDI 提取 | 受理和完成时检查源与目标。源音频身份、时间映射和相关目标不能变化。提取音高还保护目标的手工音高，合并 MIDI 时保护目标音符和归属 |
| 新建轨道或剪辑 | 允许跳过纯自动预测。需要引用新对象的后续命令仍需等待创建结果 |
| `documents.save` | 省略 `base_path` 时要求精确版本。传入 `documents.get` 的 `snapshot.path` 原值后，允许跨过纯自动预测写回，保存提交时的内容。路径必须保持一致，文件授权、归属、磁盘版本及覆盖策略照常校验 |

未声明范围的操作使用精确版本，包括删除、相对移动、重排、时间线修改、撤销重做、导入、
另存为和显式推理重置。新建或打开时，只有显式指定 `current_document_id` 才可附带版本。
旧文档的版本、对象 ID 和幂等键不能跨文档换代复用。

## 批量歌词与局部回读

`notes.patch_lyrics` 接受同一剪辑内按 ID 指定的歌词，适用于已经确定字词对应关系的场景。
若需要分词及自动分配，使用 `notes.fill_lyrics`。下例是批量修改的工具参数。

```json
{
  "document_id": "7e87b8c9-2627-433d-9247-10bb01917831",
  "base_revision": 42,
  "clip_id": 11,
  "edits": [
    {"note_id": 27, "lyric": "春"},
    {"note_id": 31, "lyric": "风"}
  ]
}
```

音符 ID 必须唯一并属于指定剪辑。任一目标无效或冲突时整批不写入。有变化的批次可一次撤销。
修改歌词会使原有发音覆盖和音素失效。自定义权限和 Connector 暴露范围需同时允许
`notes.set_lyric` 和 `notes.patch_lyrics`。

`notes.list` 可以用非空的 `note_ids` 数组筛选，按剪辑内的原有顺序返回匹配项。
重复 ID 只返回一次，不在该剪辑的 ID 不返回。`tracks.list`、`clips.list`、`notes.list`
的游标绑定文档身份、筛选范围和有序结果。无关修改不会阻断续页。若内容或顺序变化，
服务端返回 `invalid_argument` 和 `field_path=cursor`，需从第一页重读。
各页仍返回读取当时的版本，基于多页结果编辑时保留第一页的基准。

## 失败恢复

原生 JSON-RPC 读取 `error.data`，MCP 读取错误结果的 `structuredContent`，异步任务读取
终态快照的 `error`。版本冲突包含 `base_revision` 和 `actual_revision`。能够确定影响范围时，
还会返回 `object`、`field_path` 和 `changed_at`。

例如轨道 7 在版本 42 改过名字，版本 43 又发生了无关修改。使用基准 40 再次改名时，
错误详情会指出名称最后变更的版本。此时可以用 `tracks.get` 回读轨道 7，确认是否仍需改名。

```json
{
  "code": "revision_conflict",
  "message": "Base revision 40 conflicts with current revision 43",
  "operation_id": "tracks.rename",
  "document_id": "7e87b8c9-2627-433d-9247-10bb01917831",
  "base_revision": 40,
  "actual_revision": 43,
  "reason": "target_changed",
  "object": {"kind": "track", "id": 7},
  "field_path": "name",
  "changed_at": 42
}
```

| 错误 | 建议处理 |
| --- | --- |
| `revision_conflict` | `target_changed` 时只回读目标及相关输入。`document_barrier` 表示期间发生结构、历史或其他不能局部判断的变化。`document_revision` 要求精确版本。`future_revision` 需要核对版本来源。`save_path_changed` 要求重新确认保存目标 |
| `document_changed` | 停止当前计划，重新定位文档和目标。不能跟随窗口焦点自动改写目标 |
| `busy` | 结合 `reason` 判断。手势、工作流、对话框、导出占用或容量不足可以等待后有限重试，保留原基准。未保存保护需要先处理改动，不自动丢弃 |
| `too_many_requests` | 减少同时在途的请求，对明确未执行的调用有界退避 |
| `outcome_unknown` 或断连 | 先查任务、目标或文件。仅在支持幂等的操作上用同一键和同一原始请求重放，版本也要相同。改用新版本重发同一个键会触发 `idempotency_conflict` |

## 实现约束

[DocumentChanges](../../src/app/Automation/DocumentChanges.cpp) 在每个文档会话中记录各范围的最后
变更版本。准入时比较命令依赖的范围，提交时登记实际写入的范围。未知写入、结构修改和历史
导航会推进全局边界并清空更早的字段记录。新增命令只有明确覆盖所有读写依赖后才能放宽校验。
记录与版本同时推进，失败、预检和无变化的操作均不新增记录。

幂等重放先于普通忙碌及版本校验。指纹使用原始请求版本，首次提交后的版本变化不影响重放。
任务受理时保留实际版本和输入快照，完成时先检查变更范围和资源身份，再以校验后的版本提交。
自动推理沿用已有的输入签名和目标归属检查。会清除手工音素或时长的预测写回按音符编辑处理。
