# 主题 qproperty 属性清单

填写歌词界面的 `LyricWrapView` 通过独立的样式资源读取词格颜色和线宽。主题清单中的 `lyricStyleSheet` 指向这份资源。内置主题使用 `lyricwrapview.qss`。

## lyricwrapview.qss

### FillLyric--LyricWrapView

| 属性 | lite-dark 值 |
|---|---|
| cellBackgroundBrush | `NoBrush` \| `${control.fill.hover}` \| `${selection.fill}` |
| cellBorderPen | `${border.default},2` \| `${border.strong},2` \| `${selection.border},2` |
| cellLyricPen | `${text.primary}` ×4 |
| cellSyllablePen | `${text.primary}` \| `${accent.default}` \| `${status.warning}` \| `${status.error}` |
| cellListSelectedFillBrush | `${selection.inactiveFill}` |
| handleBackgroundBrush | `${border.default}` \| `${control.fill.hover}` \| `${accent.default}` |
| splitterPen | `${border.strong},1` |

复合值支持 `r,g,b,a[,width]`、`#RRGGBB`、`#AARRGGBB` 和 `${token}`。加载主题时先展开语义色，再由 `LyricWrapView::setStyleSheetContent()` 解析属性并重绘词格、选择状态和拖动手柄。

## Qt Quick 通知与提示

通知卡片的背景、文字和边框使用 `toast.*`，悬停提示卡使用 `tooltip.*`。两者的阴影使用 `shadow.popup`。

## Qt Quick 标题栏

主菜单图标使用 `icon.primary` 和 `icon.disabled`。播放和暂停图标分别使用 `accent.default` 和 `status.warning`，对应的选中背景使用 `playback.control.playingFill` 和 `playback.control.pausedFill`。

## Qt Quick 工作区

轨道、混音、钢琴卷帘、音素和参数编辑器从主题的 `colors.json` 读取语义色。主题切换时，同一编辑器无论停靠在主窗还是独立显示，都会重新绘制。时间网格使用 `editor.grid.*`，播放线使用 `editor.playhead`，参数曲线使用 `curve.*`，编辑后的音高曲线使用 `pitch.curveEdited`。两个编辑器的分割预览都使用 `editor.splitLine`。音频波形与分贝刻度的颜色映射见[音频视图设计](../design/audio-view.md#主题)。

竖排键列和 MIDI 试听键盘通过 `piano.key.white`、`piano.key.black` 与 `piano.key.divider` 读取白键、黑键与分隔线颜色。轨道侧栏和混音器电平条使用 `meter.*`，说话人混合的轨道和分割线使用 `speakerMix.*`。
