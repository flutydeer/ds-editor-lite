# 拖动时的边缘自动滚动

指针拖至视口边缘时，编辑器继续滚动并按新视口更新拖动结果。返回中部、结束拖动或取消操作时停止。指针从边缘附近向中心移动时，按下点死区可避免反向滚动。

## 每次拖动允许滚动的方向

| 入口 | 水平和垂直 | 仅水平 | 仅垂直 |
| --- | --- | --- | --- |
| `PianoRollController` | 音符框选、移动、擦除，锚点框选和拖动 | 区间选择、绘制音符、调整时长 | — |
| `TrackCanvasItem` 和 `TrackClipGesture` | 剪辑框选、移动 | 裁剪剪辑 | 外部文件拖入 |
| `ParamCurveEditor` | 锚点框选和拖动 | — | — |
| `RowReorder` | — | — | 列表重排 |

## 接入方式

`src/app/UI/Views/Common/EdgeAutoScroller` 负责按下点、方向、定时和亚像素累积。速度与步长的计算可以单独传入视口、指针和帧时长测试。调用方负责把步长应用到视口或列表，并按新的坐标继续更新手势。

1. 按下时调用 `prepareDrag()` 记录视口坐标。拖动时按当前手势设置 `setDragAxes()`，切换方向不改变原始按下点。
2. `updateDragState()` 在指针位移达到系统拖动阈值后计算速度。进入有效热区时启动计时器，离开时停止。
3. `frame(dtMs)` 提供实际帧时长。`computeDragStep()` 计算整数步长。滚动后，画布通过 `clampToRect()` 将指针限制在视口内，重新换算场景坐标并更新选择或拖动预览。这样即使没有新的移动事件，选择范围也会随视口变化。
4. 释放或取消手势时调用 `stopDrag()` 结束滚动。

外部文件从其他窗口拖入时没有画布内的按下点。`TrackCanvasItem` 直接调用不带死区的 `velocity()` 和 `computeStep()`，进入上下边缘热区即可滚动。

## 速度模型

`EdgeAutoScrollConfig` 默认采用水平 72 px、垂直 56 px 的热区，最大速度分别为 1,200 px/s 和 800 px/s。`baseSpeed` 为 80 px/s，定时器间隔为 16 ms。实际位移使用经过的时间计算。

以从热区内侧向屏幕边缘深入的距离为 `depth`，单侧速度大小为

```text
strength = clamp(depth / hotZone, 0, 1)
speed    = baseSpeed * strength + (maxSpeed - baseSpeed) * strength²
```

左、上两侧为负方向，右、下两侧为正方向。小视口上两侧热区重叠时，方向相反的贡献相互抵消。`computeStep()` 将速度乘以帧时长后加上上帧余量，取整数作为步长并保留剩余的小数。在恒定速度下，累积位移与理论位移的差小于 1 像素。

## 按下点死区

当按下点已经位于某侧热区时，将这一侧的有效热区收窄到按下点与该边的距离，下限为 1 个逻辑像素。

```text
effectiveHotZone = pressDist >= hotZone ? hotZone : max(pressDist, 1.0)
```

例如，从视口左上角开始向右下方框选，指针到左边和上边的距离都在增加，因此不会向左上滚动。反向拖向边缘时，超过原始按下点深度才开始滚动。各边和各轴独立处理，横穿视口到另一侧时使用该侧原有的热区。

离开热区再返回时仍与最初的按下位置比较。按下点恰好落在边缘时，最小热区保证指针继续向外拖动仍可滚动。相关速度、累积和边界用例见 `src/tests/TestEditorInteraction/tst_edge_scroll.cpp`。
