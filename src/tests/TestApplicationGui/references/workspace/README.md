# 界面像素基准

三个压缩包保存迁移前主分支在对应平台上的默认 Widgets 界面。原图来自提交 `b0219cabc381c0d196d16f7365981d0de5006d6a` 的[三平台 CI 图库](https://github.com/flutydeer/ds-editor-lite/actions/runs/46299420275)，保留原始 PNG、主题和采集方式。

CI 按模块和场景配对原图与当前截图。`comparison.json` 与 `differences/` 保留原尺寸、全图最大 RGB 通道差、通道差大于 8/255 的像素数和原有差图。尺寸变化及窗框采集来源变化单独列入 `pixel-review/review.md`。同尺寸且采集范围一致的配对另有连片像素差异和原图坐标，细线也纳入审阅。

每个主题以「About」基准的正文主色检查四个跨平台稳定的 Dialog 场景。正文区域大面积丢失主题色、原场景缺少候选图或差图时，截图检查会失败。其余视觉差异供审阅。
