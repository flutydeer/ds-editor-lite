# 主题开发工作流

## 主题系列与外观变体

主题按两级组织：

- **主题系列**是用户选择的“一套主题”，以目录名作为稳定 ID。系列目录包含 `theme.json`。
- **外观变体**是系列内的一份完整配色，放在系列目录的子目录中，每个变体有独立的 `manifest.json`。

一个系列可以声明任意数量的变体，但同一种 `colorType` 最多出现一次。常见的双变体系列同时提供 `dark` 和 `light`，只有单一外观的系列只声明其中一个。内置的 `lite` 和 `neutral` 都同时提供深色与浅色变体。

```text
themes/
  lite/
    theme.json
    base.qss
    lyricwrapview.qss
    dark/
      manifest.json
      colors.json
      controls.qss
      app-color-palette.json
    light/
      manifest.json
      colors.json
      controls.qss
      app-color-palette.json
```

系列清单示例：

```json
{
    "name": "Lite",
    "author": "FlutyDeer",
    "variants": ["dark", "light"]
}
```

变体清单沿用原有字段，描述该变体自己的显示名、外观类型与资源文件：

```json
{
    "name": "Lite Dark",
    "colorType": "dark",
    "colors": "colors.json",
    "styleSheets": ["base.qss", "controls.qss"],
    "appColorPalette": "app-color-palette.json",
    "lyricStyleSheet": "lyricwrapview.qss"
}
```

变体清单中的资源路径相对于变体目录。如果变体目录中没有该文件，加载器会再到系列根目录查找，因此多个变体可以共享样式表。所有路径都必须是系列内部的相对路径，不允许 `..` 或绝对路径。

## 外观模式与解析

设置层保存两个独立字段：

- `themeId`：主题系列 ID，默认 `lite`。
- `themeMode`：外观模式，取值为 `system`、`light` 或 `dark`，默认 `system`。

运行时按以下规则选出实际变体：

1. 显式选择 `light` 或 `dark` 时，优先使用 `colorType` 与之匹配的变体。
2. 系列没有匹配变体时，使用该系列声明的第一个可用变体，外观模式保持不变。
3. `system` 根据系统当前浅色或深色外观选择匹配变体。单变体系列不随系统外观变化。
4. 系列不存在，或系列内所有变体都加载失败时，回退到默认系列 `lite` 并沿用当前外观模式。加载失败不会破坏当前已应用的主题。

## 内置主题与资源

内置主题编译进 `lite_res.qrc`，修改主题文件后必须重新构建。内置变体必须在 `colors.json` 中提供完整的公开 token 集合。CMake 配置时比较所有内置变体的键集，运行期加载器也会拒绝缺少公开 token 的变体。自定义主题可以额外定义 token，但 QML 生成的 `Theme` 属性只覆盖公开集合。

`lite` 是默认主题系列，中性灰阶之外保留蓝色 accent。`neutral` 基于 `lite` 的布局与明度阶梯，但把所有中性色阶的 OKLCH 彩度设为 0，去掉了原有灰阶的冷色偏。它保留蓝色 accent，同时把列表选中态（`list.*`）、开关选中轨道（`switch.trackOn`）和主要按钮（`button.primary.*`）改为中性灰，状态色和说话人业务色保持不变。

## 外部主题目录

设置 `DS_EDITOR_THEME_DIR` 后，主题加载器会把该目录视为主题根目录。外部目录中的系列只要存在 `theme.json` 就整体覆盖同名内置系列。一次加载只使用一个来源，不会把外部文件和内置文件混合。

可通过环境变量指定本次启动的主题：

```powershell
$env:DS_EDITOR_THEME = "neutral"
$env:DS_EDITOR_THEME_MODE = "light"
```

`DS_EDITOR_THEME` 指定系列 ID，`DS_EDITOR_THEME_MODE` 指定外观模式。未设置时使用外观设置中保存的值。环境变量只覆盖本次启动的初始主题，应用启动后仍可在“选项 > 通用”中即时切换主题系列和外观模式。

## 手动重载

应用启动后按 `Ctrl+Shift+F5` 会重新读取当前主题变体。加载失败时保留已应用的主题，并通过通知和日志报告错误。

## 调色约定

`colors.json` 提供 Qt Quick 界面的语义色。`app-color-palette.json` 管理轨道、片段和说话人等业务颜色。`lyricStyleSheet` 指定歌词填写界面使用的样式资源，`styleSheets` 指定音频格式对话框所用的 Qt 样式表。样式表通过 `${token}` 引用主题中的语义色。
