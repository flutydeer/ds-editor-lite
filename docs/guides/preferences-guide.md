# 首选项页面开发指南

设置由 `AppOptions` 持久化。`AppOptionsDialog` 按需创建页面模型并加载 Qt Quick 表单。给现有页面增加一个设置时，可以从 `Setting.FingerDraw` 入手，沿着常规页的读写路径查看各层职责。

## 定义设置和默认值

1. 在 `src/app/Model/AppOptions/Options/` 中找到所属的选项组。为字段设置默认值，在 `load()` 中处理缺失和无效值，在保存时写回稳定的 JSON 键。枚举建议使用稳定字符串，避免把显示文字或列表下标写入配置。
2. 新增选项组时，实现 `IOption`，在 `AppOptionsGlobal::Option` 中注册分组。将实例接入 `AppOptions` 的初始化、读取和 `saveAndNotify()`。读取配置的实际位置可查询 `appOptions->configPath()`，文件名为 `appConfig.json`。
3. 在 `src/app/Global/SettingKey.h` 中声明页面使用的 `Setting::Key`。`DsEditor.Options` 把它注册给 QML。界面键负责定位设置项，存储键和可翻译标签各自独立。

## 实现页面模型

页面模型位于 `src/app/UI/Dialogs/Options/Pages/`，继承 `OptionPageModel`。

- `values()` 返回 `OptionValues`。下拉选项由 `choices()` 提供，每个选项带有稳定的 `value` 和可翻译的 `text`。值变化时发送 `valuesChanged`，选项文案变化时发送 `labelsChanged`。
- `commit(key, value)` 校验新值并提交，对使用设置服务的页面可参考 `GeneralPage` 的 `readSettings()` 与快照更新流程。需要同时通过自动化读写的字段也要接入 `SettingsAutomationFacade` 和适配器。
- 写入失败时用 `fail()` 通知宿主。需要延迟确认或结束编辑的页面可以实现 `finish()`，在离开页面时完成检查。

## 编写表单

`OptionsForm` 从 `sections` 建立分组和行。以下是 `GeneralSettings.qml` 中一个开关的最小示例。

```qml
import QtQuick
import DsEditor.Options

OptionsForm {
    sections: [{
        title: qsTranslate("GeneralPage", "Pen and Touch"),
        rows: [{
            name: "generalDrawWithFinger",
            key: Setting.FingerDraw,
            kind: OptionsForm.Toggle,
            label: qsTranslate("GeneralPage", "Draw parameters with finger")
        }]
    }]
}
```

共用控件通过 `SettingsBinding` 提交用户操作，随后重新读取模型值。这样即使写入被拒绝、等待确认或被限制到合法范围，控件仍能显示当前生效的值。路径列表的选择、草稿和重排由 `SettingsPathEditor` 维护。特殊控件沿用同一提交约定，避免用属性变化信号把程序刷新再次写回模型。

## 注册新页面

1. 在 `AppOptionsDialog.cpp` 的 `pages` 中填写分组、可翻译标题、图标和 QML 文件名，在 `ensurePage()` 中创建对应模型。
2. 在 `src/app/Resources/lite_res.qrc` 注册表单，确保 `pageSource()` 能从 `qrc:/ui/options/` 加载它。
3. 需要菜单直达时，在 `MainMenuCommands` 沿用 `openAppOptions()`，将页面分组和发起命令的窗口一起传入。
4. 按[本地化指南](localization.md)更新翻译。验证首次打开、外部修改、切换语言、保存后重开，以及失败后继续编辑的行为。
