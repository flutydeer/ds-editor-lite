# 开发者选项与事件诊断

「开发者选项」中的诊断开关控制 `EventDiagFilter` 的事件循环性能日志。通用的配置和表单接入方式见[首选项开发指南](../guides/preferences-guide.md)。

### 配置数据层

`DeveloperOption` 遵循现有 `Option` 类模式（键名 `"developer"`，持久化在 `appConfig.json` 的 `developer` 节点）：

```cpp
class DeveloperOption final : public IOption {
public:
    explicit DeveloperOption() : IOption("developer") {};
    void load(const QJsonObject &object) override;
    void save(QJsonObject &object) override;
    LITE_OPTION_ITEM(bool, enableDiagnostics, false)
};
```

配置项用 `LITE_OPTION_ITEM` 宏声明，自动生成 JSON key 与序列化辅助方法。

### UI 层

`DeveloperPage` 继承 `OptionPageModel`，负责提供选项值、提交修改和组织诊断信息。`DeveloperSettings.qml` 负责展示开关和状态树。`AppOptionsDialog` 在打开页面时创建模型。

### 与 MainWindow 的联动

`EventDiagFilter` 不再无条件安装：

1. `MainWindow` 构造时调用 `updateDiagnosticFilter()`；
2. 按 `appOptions->developer()->enableDiagnostics` 决定安装/卸载过滤器；
3. 监听 `AppOptions::optionsChanged`，`DeveloperOptions` 变化时实时生效，无需重启。

## 配置 JSON 格式

```json
{
    "developer": {
        "enableDiagnostics": false
    }
}
```

## 后续扩展方向（未实施）

- 内部调试面板开关
- 性能分析工具入口
- 实验性功能开关
- 日志级别调整

添加新选项：在 `DeveloperOption` 中用 `LITE_OPTION_ITEM` 声明配置项 + 在 `DeveloperPage` 添加对应 UI 控件即可。

## 关键文件

- `src/app/Model/AppOptions/Options/DeveloperOption.h/.cpp`
- `src/app/UI/Dialogs/Options/Pages/DeveloperPage.h/.cpp`
- `src/app/UI/Window/MainWindow.cpp`（`updateDiagnosticFilter()`）
- `src/app/UI/Views/MainTitleBar/MainMenuView.cpp`（菜单入口）
- 完整添加选项页面流程见项目 skill `add-option-page`
