# 界面像素基准

三个压缩包保存迁移前主分支在对应平台上的默认 Widgets 界面。原图来自提交 `b0219cabc381c0d196d16f7365981d0de5006d6a` 的[三平台 CI 图库](https://github.com/flutydeer/ds-editor-lite/actions/runs/46299420275)，保留原始 PNG、主题和采集方式。

CI 按模块和交互场景配对原图与当前截图。截图产物中的 `comparison.json` 列出每处的尺寸、最大 RGB 通道差、差异超过 8/255 的像素数和对应差图。像素按原尺寸比较，尺寸变动计入差异。新增场景和缺少的原场景单独记录。
