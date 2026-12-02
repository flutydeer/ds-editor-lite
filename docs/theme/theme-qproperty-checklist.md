# 主题 qproperty 属性清单

本清单罗列 `src/app/Resources/theme/lite-dark/*.qss` 中通过 `qproperty-*` 写入 C++ Q_PROPERTY 的全部属性，作为**新主题的必填清单**。

## 为什么必须填全

`qproperty-*` 是**一次性赋值**：从主题 A 切换到主题 B 时，B 漏写的属性会**残留 A 的值**，不会自动回到 C++ 默认值。C++ 中的默认值仅在"QSS 完全没有该规则"时作为首次加载的回退，不能作为主题切换的回退。因此：

- 新主题必须覆盖下表中的**每一项**；
- 主题切换测试应使用"深 → 浅 → 深"往返验证，而不是分别启动各主题；
- 将来做多主题时建议加自动校验脚本，对比各主题声明的 qproperty 集合是否一致；
- 新增 qproperty 时须同步更新本清单；
- **组合选择器里的每个类都必须声明该属性**。Qt 在 `QStyleSheetStyle::polish()` 阶段对每条
  `qproperty-*` 调用 `metaObject->indexOfProperty()`，找不到就打印
  `does not have a property named ...` 警告，而且每次 polish 都会重复。后端独有的属性必须
  另起单类规则，不能塞进共用的组合选择器。自动校验见
  `GuiComponentTests::themeQssPropertiesResolveForAllTargets`（静态扫描全部主题 QSS 与 C++ 头文件）
  和 `ApplicationGuiTests::themeQssDoesNotWarnOnAudioBackends`（两主题 × 两后端的运行时 polish 检查）。

值列为 lite-dark 当前值，供新主题参考。标注（非颜色）的属性为尺寸/开关类，通常各主题取相同值，但同样必须显式写出。

## controls.qss

### SVS--SeekBar（SVS::SeekBar）
| 属性 | lite-dark 值 |
|---|---|
| trackInactiveColor | #60FFFFFF |
| trackActiveColor | #9BBAFF |
| thumbFillColor | #9BBAFF |
| thumbBorderColor | #454545 |

### TimeGraphicsView
| 属性 | lite-dark 值 |
|---|---|
| barLineColor | `${editor.grid.bar}` |
| beatLineColor | `${editor.grid.beat}` |
| commonLineColor | `${editor.grid.subdivision}` |
| playPosIndicatorColor | `${editor.playhead}` |
| lastPlayPosIndicatorColor | `${editor.lastPlayhead}` |
| rubberBandBorderColor | `${editor.selection.border}` |
| rubberBandFillColor | `${editor.selection.fill}` |

### DividerLine
| 属性 | lite-dark 值 |
|---|---|
| lineMargin（非颜色） | 12px |
| lineColor | #1D1F26 |

### OptionsCardItem>DividerLine
| 属性 | lite-dark 值 |
|---|---|
| lineMargin（非颜色） | 0px |

### SeekBar（全局命名空间）
| 属性 | lite-dark 值 |
|---|---|
| trackInactiveColor | rgba(0, 0, 0, 32) |
| trackActiveColor | #709CFF |
| thumbBorderColor | #FFFFFF |

### SwitchButton
| 属性 | lite-dark 值 |
|---|---|
| trackOffColor | ${switch.trackOff} |
| trackOnColor | ${switch.trackOn} |
| thumbOffColor | ${switch.thumbOff} |
| thumbOnColor | ${switch.thumbOn} |
| trackOffDisabledColor | ${switch.trackOff.disabled} |
| trackOnDisabledColor | ${switch.trackOn.disabled} |
| thumbOffDisabledColor | ${switch.thumbOff.disabled} |
| thumbOnDisabledColor | ${switch.thumbOn.disabled} |

### ProgressIndicator
| 属性 | lite-dark 值 |
|---|---|
| inactiveColor | rgba(255, 255, 255, 72) |
| normalTotalColor | #9BBAFF |
| normalSecondaryColor | #9FBDFF |
| normalCurrentTaskColor | #71DAFF |
| warningTotalColor | #FFCD9B |
| warningSecondaryColor | #FFCC99 |
| warningCurrentTaskColor | #FFDA71 |
| errorTotalColor | #FF9B9D |
| errorSecondaryColor | #FFABAD |
| errorCurrentTaskColor | #FFABDD |

### OverlayScrollBar
| 属性 | lite-dark 值 |
|---|---|
| handleColor | #FFFFFF |

### SplitterOverlayGrip
| 属性 | lite-dark 值 |
|---|---|
| highlightColor | rgba(255, 255, 255, 80) |

### TrackColorSwatchWidget
| 属性 | lite-dark 值 |
|---|---|
| selectedBorderColor ※ | `${text.emphasis}` |
| hoverBorderColor ※ | `${control.foreground.disabled}` |

### LevelMeter
| 属性 | lite-dark 值 |
|---|---|
| dimmedColor | `${meter.dimmed}` |
| clippedColor | `${meter.clipped}` |
| safeColor | `${meter.safe}` |
| warnColor | `${meter.warning}` |
| criticalColor | `${meter.critical}` |
| currentValueColor | `${meter.readout}` |
| peakHoldColor | `${meter.peakHold}` |
| valueBackColor | `${meter.readoutBack}` |

### TimelineView
| 属性 | lite-dark 值 |
|---|---|
| playheadColor | `${editor.playhead}` |
| barScaleColor | `${editor.playhead}` |
| barTickColor | `${timeline.ruler.barTick}` |
| beatScaleColor | `${timeline.ruler.beatScale}` |
| beatTickColor | `${timeline.ruler.beatTick}` |
| subdivisionFromColor | `${timeline.ruler.subdivisionFrom}` |
| subdivisionToColor | `${timeline.ruler.subdivisionTo}` |
| loopMarkerColor | `${editor.loop}` |
| loopMarkerDisabledColor | `${editor.loopDisabled}` |
| piecePendingColor | `${timeline.task.pending}` |
| pieceRunningColor | `${timeline.task.runningLow}` |
| pieceSuccessColor | `${timeline.task.success}` |
| pieceFailedColor | `${timeline.task.failed}` |

### TabPanelTitleBar
| 属性 | lite-dark 值 |
|---|---|
| iconColor | rgb(240, 240, 240) |
| iconDisabledColor | rgba(240, 240, 240, 102) |
| iconOnColor | #9BBAFF |
| iconOnDisabledColor | rgba(155, 186, 255, 102) |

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

复合值兼容旧格式 `r,g,b,a[,width]` 与单值 `#RRGGBB`/`#AARRGGBB`/`${token}`（token 由
`ThemeColorResolver` 先行展开为十六进制字面量，`QssParser` 再做解析）。主题切换时
`LyricWrapView::setStyleSheetContent()` 重新解析属性并重绘既有 cell/list/handle/splitter。

## popups.qss

### ToastWidget
| 属性 | lite-dark 值 |
|---|---|
| shadowColor | rgba(0, 0, 0, 32) |

### ToolTip

提示卡从 `shadow.popup` 读取阴影颜色。卡片背景、边框和辅助文字分别使用 `tooltip.background`、`tooltip.border` 和 `tooltip.text`。

## title-bar.qss

### TempoPopupWidget TapTempoButton#btnTapTempo
| 属性 | lite-dark 值 |
|---|---|
| progressColor | rgba(155, 186, 255, 80) |

### MainMenuView
| 属性 | lite-dark 值 |
|---|---|
| iconColor | #E0E0E0 |
| iconDisabledColor | #909090 |

这两个属性同时给菜单项图标和主菜单栏的三点溢出按钮图标着色，主题切换时由 `rebuildIcons()` 统一重新生成。溢出按钮是普通 `QAction`，不需要单独的样式表规则，见 `design/adaptive-main-menu-bar.md`。

### FilePopupWidget
| 属性 | lite-dark 值 |
|---|---|
| iconColor | #C8C9CC |

### PlaybackView

播放和暂停图标分别使用 `accent.default` 和 `status.warning`。对应的选中背景分别使用 `playback.control.playingFill` 和 `playback.control.pausedFill`。

## track-editor.qss

### TrackControlView>LevelMeter
| 属性 | lite-dark 值 |
|---|---|
| padding（非颜色） | 0 |
| spacing（非颜色） | 1 |
| clipIndicatorLength（非颜色） | 6 |
| showValueWhenHover（非颜色） | false |
| dimmedColor | transparent |
| clippedColor | `${meter.clipped}` |
| safeColor | `${meter.safe}` |
| warnColor | `${meter.warning}` |
| criticalColor | `${meter.critical}` |
| currentValueColor | `${meter.readout}` |

### TracksGraphicsView
| 属性 | lite-dark 值 |
|---|---|
| selectedTrackColor | `${surface.raised}` |
| clipSelectedBorderColor ※ | `${text.emphasis}` |

### InfoLaneView（含子类 TimeSignatureLaneView）
| 属性 | lite-dark 值 |
|---|---|
| textColor | `${text.secondary}` |
| markerColor | `${text.secondary}` |
| hoverFillColor | `${control.fill.hover}` |
| barLineColor | `${editor.grid.bar}` |
| beatLineColor | `${editor.grid.beat}` |
| commonLineColor | `${editor.grid.subdivision}` |
| playheadColor | `${editor.playhead}` |
| lastPlayheadColor | `${editor.lastPlayhead}` |

### TrackListHeaderView
| 属性 | lite-dark 值 |
|---|---|
| iconCheckedColor | `${accent.default}` |

## clip-editor.qss

### PianoKeyboardView
| 属性 | lite-dark 值 |
|---|---|
| whiteKeyColor | `${piano.key.white}` |
| blackKeyColor | `${piano.key.black}` |
| dividerColor | `${piano.key.divider}` |

### PianoRollGraphicsView
| 属性 | lite-dark 值 |
|---|---|
| noteFontPixelSize（非颜色） | 13 |
| whiteKeyColor | `${editor.canvasAlternate}` |
| blackKeyColor | `${piano.roll.blackRow}` |
| octaveDividerColor | `${piano.roll.octaveDivider}` |
| noteSelectedBorderColor ※ | `${piano.roll.noteSelectedBorder}` |
| noteHandleFillColor | `${piano.roll.noteHandle.fill}` |
| noteHandleBorderColor | `${piano.roll.noteHandle.border}` |
| noteHandleGripColor | `${piano.roll.noteHandle.grip}` |
| pronunciationTextColor | `${piano.roll.pronunciation}` |
| anchorColor | `${curve.anchor}` |
| anchorSelectedColor | `${curve.anchorSelected}` |
| anchorCurveColor | `${curve.anchor}` |
| anchorPreviewColor | `${curve.anchorSelected}` |
| clipRangeOverlayColor | `${piano.roll.overlay}` |
| splitLineColor | `${editor.splitLine}` |
| paramGraduateColor | `${curve.guide}` |
| paramOriginalCurveColor | `${curve.original}` |
| paramEditedCurveColor | `${curve.edited}` |
| paramBackgroundLayerColor | `${editor.canvasAlternate}` |

### ParamEditorGraphicsView
| 属性 | lite-dark 值 |
|---|---|
| paramGraduateColor | `${curve.guide}` |
| paramOriginalCurveColor | `${curve.original}` |
| paramEditedCurveColor | `${curve.edited}` |
| paramBackgroundLayerColor | `${editor.canvasAlternate}` |

> Speaker Mix 绘图区颜色已迁移为主题 token `speakerMix.plot.*`（绘制代码直接读
> `ThemeManager::semanticColor`），不再经 qproperty 桥，见 theme-token-map.md。

### PhonemeView
| 属性 | lite-dark 值 |
|---|---|
| hintTextColor | `${phoneme.hint}` |
| textColor | `${phoneme.text}` |
| positionLineColor | `${phoneme.positionLine}` |
| noteBoundaryColor | `${phoneme.noteBoundary}` |
| waveformColor | `${phoneme.waveform}` |

### AudioViewGraphicsView 与 AudioViewRhiWidget 共用
| 属性 | lite-dark 值 |
|---|---|
| laneBackgroundColor | `${editor.canvasAlternate}` |
| laneSeparatorColor | `${border.subtle}` |
| waveformCenterLineColor | `${piano.roll.octaveDivider}` |
| clipRangeOverlayColor | `${piano.roll.overlay}` |
| barLineColor | `${editor.grid.bar}` |
| beatLineColor | `${editor.grid.beat}` |
| commonLineColor | `${editor.grid.subdivision}` |
| playPosIndicatorColor | `${editor.playhead}` |
| lastPlayPosIndicatorColor | `${editor.lastPlayhead}` |

### AudioViewRhiWidget 独有
| 属性 | lite-dark 值 |
|---|---|
| emptyViewBackgroundColor | `${editor.canvasAlternate}` |

`AudioViewGraphicsView` 是 `QGraphicsView`，空画布由 QSS 的 `background:` 绘制，没有
`emptyViewBackgroundColor` 属性。RHI 后端自行清屏，才需要这个属性。两者历史上一度被写进
同一条组合选择器，导致启动时反复出现属性缺失警告。共用块与后端独有块现在分开，
新增后端独有属性时也必须分开写。

### ClipEditorToolBarView
| 属性 | lite-dark 值 |
|---|---|
| iconColor | rgb(240, 240, 240) |
| iconDisabledColor | rgba(240, 240, 240, 102) |
| iconOnColor | #9BBAFF |
| iconOnDisabledColor | rgba(155, 186, 255, 102) |

## mix-console.qss

### Fader
| 属性 | lite-dark 值 |
|---|---|
| trackInactiveColor | `${mix.fader.trackInactive}` |
| thumbFillColor | `${mix.fader.thumbFill}` |
| thumbBorderColor | `${mix.fader.thumbBorder}` |

### PanSlider
| 属性 | lite-dark 值 |
|---|---|
| centerGraduateColor | `${mix.pan.centerGraduate}` |

## dialogs.qss

### SpeakerMixBar
| 属性 | lite-dark 值 |
|---|---|
| trackColor | `${speakerMix.track}` |
| segmentTextColor | `${speakerMix.segmentText}` |
| dividerColor | `${speakerMix.divider}` |
| dividerDraggingColor | `${speakerMix.dividerDragging}` |

## 过渡属性（※）

标 ※ 的属性画在 AppColorPalette 的 12 种业务色之上，需要与全部业务色保持对比度，单一 QSS 值在浅色主题下未必对所有色块可用。将来可能改为从 AppColorPalette 按色号推导（如 `palette.clipSelectionBorder(index)`）或按对比度计算，届时从本清单移除。对应代码处均有 `// NOTE: transitional` 注释。

## 不在本清单范围的颜色

- **AppColorPalette 业务色**：轨道色、音符色、说话人色等按色号取值的业务语义色，走 `AppColorPalette` + JSON，不经 QSS；
- **交互 alpha 档位**：悬停/按下/激活等状态透明度、动画插值端点保留在 C++，QSS 只提供基色；
- **标题栏系统按钮**：Windows 使用 Segoe 字体字形；非 Windows 运行时由
  `MainTitleBar`/`TabPanelTitleBar`/`DialogTitleBar` 用 `IconUtils` 把单色 SVG 按
  `icon.primary`/`icon.disabled` 蒙版着色，主题与最大化/还原状态变化时统一重建；
