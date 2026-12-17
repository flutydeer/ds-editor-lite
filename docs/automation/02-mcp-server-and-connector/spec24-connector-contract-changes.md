# 连接器契约变更：spec 2.4 迁移

本文记录 spec 2.4 迁移对**已发布自动化契约**的破坏性变更。这些改动没有对应的兼容层，按旧契约编写的连接器客户端会静默失效或超时，因此单独成文。

适用范围：`docs/automation/02-mcp-server-and-connector/public-tool-matrix.md` 描述的公开工具面。

## 设置字段改名

| 旧字段 | 新字段 | 状态 |
|---|---|---|
| `gameDirectory` | — | **已移除**（全仓 0 命中） |
| `pitchModelPath` | — | **已移除**（全仓 0 命中） |
| — | `noteAnalyzer` | 新增（全仓 26 处） |
| — | `pitchAnalyzer` | 新增（全仓 28 处） |

分析器不再由固定路径指定，而是由「已安装分析器」推导。旧客户端读取或写入旧字段不会报错，但也不会生效。

## 提取能力的 `models[]`

旧契约：固定返回 `rmvpe`（音高）与 `game`（音符）两项。

新契约：**每个已安装分析器一项**，`id` 形如 `包:inference/贡献`。

影响：按数组下标或按固定 `id` 取值的客户端会取错项或取不到。应按 `id` 前缀匹配，或先枚举再按能力筛选。

## `packages.refresh` 的终态

单包失败仍以 `succeeded` 终态结束，失败项走 `application_result.failures`，同一结果里可以同时存在成功加载的包。扫描整体失败才以 `failed` 终态结束，例如全部包都打不开、扫描中途异常、包元数据服务未就绪。

影响：**以「结果里有没有坏包」预测任务终态的客户端会误判**。客户端等 `succeeded`、`failed` 或 `canceled` 任一终态，再读结果里的 `failures`。这条终态划分在 spec 2.4 迁移前就已存在。

## 错误字段路径

`fieldPath` 由 `language` 改为 `language_id`。

影响：按字符串精确匹配 `fieldPath` 做错误提示的客户端会匹配不到。

## `g2p_id`

事实上已被弃用，但**尚未完全移除**（全仓仍有 3 处引用）。

影响：客户端不应再依赖该字段。它是否会在后续版本中移除尚未确定。

## 尚未核实的两项

以下两条在本次核对中未能确认，需要与实现方对账后再补入本文：

1. `models[]` 的精确 JSON 形状（本文只确认了「每分析器一项」与 `id` 的构造方式，未确认其余字段）。
2. `application_result.failures` 的条目标结构。

## 核对依据

- 字段命中统计：对 `src` 全目录 *.cpp/*.h 计数（`gameDirectory` 0、`pitchModelPath` 0、`noteAnalyzer` 26、`pitchAnalyzer` 28、`g2p_id` 3、`language_id` 47）。
- `public-tool-matrix.md` 已补记 `packages.refresh` 的终态口径，设置字段改名、`models[]`、`g2p_id` 与错误字段路径这四项仍无对应描述。
- 基线：`ds-editor-lite` 分支 `synthrt/spec2.4-uptake`，提交 `76d64402d`。
