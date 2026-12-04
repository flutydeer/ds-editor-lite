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
  `does not have a property named ...` 警告，而且每次 polish 都会重复。各类专用的属性应单独声明。
  `GuiComponentTests::themeQssPropertiesResolveForAllTargets` 检查主题 QSS 与 C++ 属性是否匹配。

值列为 lite-dark 当前值，供新主题参考。标注（非颜色）的属性为尺寸/开关类，通常各主题取相同值，但同样必须显式写出。

## controls.qss

### SVS--SeekBar（SVS::SeekBar）
| 属性 | lite-dark 值 |
|---|---|
| trackInactiveColor | #60FFFFFF |
| trackActiveColor | #9BBAFF |
| thumbFillColor | #9BBAFF |
| thumbBorderColor | #454545 |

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

## Qt Quick 标题栏

主菜单图标使用 `icon.primary` 和 `icon.disabled`。播放和暂停图标分别使用 `accent.default` 和 `status.warning`，对应的选中背景使用 `playback.control.playingFill` 和 `playback.control.pausedFill`。

## Qt Quick 工作区

轨道、混音、钢琴卷帘、音素和参数编辑器从主题的 `colors.json` 读取语义色。主题切换时，同一编辑器无论停靠在主窗还是独立显示，都会重新绘制。时间网格使用 `editor.grid.*`，播放线使用 `editor.playhead`，参数曲线使用 `curve.*`。音频波形与分贝刻度的颜色映射见[音频视图设计](../design/audio-view.md#主题)。

## clip-editor.qss

### HorizontalPianoKeyboardView

| 属性 | 语义色 |
|---|---|
| whiteKeyColor | `piano.key.white` |
| blackKeyColor | `piano.key.black` |
| dividerColor | `piano.key.divider` |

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
