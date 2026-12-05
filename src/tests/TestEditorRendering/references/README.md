# 片段边缘与音高虚线

两份 PNG 以迁移前的 `b0219cabc` 为基准，用 Qt 6.11.2 生成。测试直接读取原图。

- `clip-edges.png` 记录 `AbstractClipView::paint` 先填充圆角片段、再描活动边框的结果。每格 190 × 110 像素，两行对应两种片段尺寸，两列对应整数和半像素视口偏移。
- `pitch-dashes.png` 记录 `PitchEditorView::drawCurveLayer` 在 1.5 倍缩放下沿连续曲线绘制的虚线。使用不透明度通道比对裁切前后可见的笔迹和虚线相位。
