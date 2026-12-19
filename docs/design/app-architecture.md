# 应用架构

`DsEditorLite` 将应用入口、运行时和领域库组合成桌面编辑器。工程数据与编辑历史独立于呈现窗口，同一工程的底部面板可以在主窗口和分离窗口之间移动。窗口关系和位置恢复见[分离编辑窗口](detached-panel-window.md)。

## 模块边界

- `src/libs/` 存放独立的领域模型和基础能力。需要在多个界面或无界面流程中共享的规则，优先放到拥有该行为的库中。
- `src/app/Bootstrap/` 负责进程启动和窗口环境。`Model/`、`Controller/` 和 `Modules/` 组织应用状态、编辑操作和业务服务。`Automation/` 提供命令和数据接口。
- `src/app/UI/` 负责窗口和交互。Qt Quick 场景承载视图，QML 负责控件、布局与声明式绑定。依赖模型身份、撤销历史或多次输入的编辑操作由 C++ 模型和控制器管理。

构建目标的边界以 [应用 CMake 配置](../../src/app/CMakeLists.txt)为准。`EditorRuntime` 是对象库，收集应用源码时排除已由其他目标编译的文件。通用界面代码由 [EditorGuiCore](../../src/app/UI/CMakeLists.txt) 显式列出，包含独立的元对象生成和着色器资源。新增文件时检查所属目标，避免重复编译。新增 QML 还需注册运行时资源并检查[翻译提取范围](../guides/localization.md)。

## 从输入到画布

`EditorWorkspaceHost` 提供当前工程的轨道和剪辑编辑入口。画布将 Qt 的鼠标、触摸、触控笔和键盘输入转换成编辑操作。编辑期间临时状态用于预览，提交或取消由相应编辑器处理。绘制和命中测试都需要反映当前视口和手势的结果。

### 钢琴卷帘

`PianoRollCanvasItem` 对接 Qt Quick 事件和无障碍接口。`PianoRollController` 协调工具、自动滚动和输入中断，`PianoRollScene` 提供当前剪辑、视口和坐标换算。

`PianoRollNoteEditor` 负责音符选择与编辑，`PianoRollPitchEditor` 管理音高笔画和锚点操作，`PianoRollTextEditor` 处理内联编辑。`PianoRollRenderer` 读取场景和编辑预览，维护文字和图层缓存并准备帧内容。其他轨道的参考音符遵循[独立的缓存规则](ghost-note-design.md)。

### 轨道

`TrackCanvasItem` 管理视口与输入分发。`TrackClipGesture` 持有选择、拖动、复制和裁剪中的临时位置。`TrackClipLayer` 从当前模型和手势计算剪辑布局，按显示顺序绘制、按相反顺序命中。即使下一帧尚未绘制，查询也应反映刚完成的编辑或撤销。

粘贴音频时，菜单预览复用当前工程中路径、引用目录和内容摘要都匹配的已加载音源。找不到匹配项时仍显示剪辑位置与范围，悬停不会触发新音源的解码。

### 参数编辑器

`ParamEditorItem` 维护视口、播放位置和公共输入入口。`ParamEditorTarget` 定义编辑操作与中断契约。`ParamCurveEditor` 处理参数曲线，`SpeakerMixEditorView` 处理[声线混合](speaker-mix-editor.md)。切换编辑目标时丢弃原目标未完成的操作，避免正在进行的笔画写入另一种参数。

## 共用呈现规则

`EditorRoundedRect` 计算圆角半径、描边和覆盖范围。画布在生成图元、纹理和软件绘制时使用同一套几何约定。轨道和钢琴卷帘通过 `EditorCanvasItem::appendSplitIndicator()` 生成分割预览，颜色来自 `editor.splitLine`。主题令牌的职责见[主题语义映射](../theme/theme-token-map.md)。

常用尺寸和字号通过 `UiMetrics` 共享。`RowReorder` 协调行拖动和边缘滚动，具体列表决定能否落下以及怎样修改数据。设置控件通过 `SettingsBinding` 提交并读回生效的值，日志表格由 `LogViewport` 维护跟随和滚动位置。表单只需绑定这些状态并转发用户操作。

## 验证行为

坐标、选择和渲染规则可以脱离完整窗口检查。编辑器集成测试从已公开的视图入口发送输入，核对模型、撤销、焦点和可见输出。检查主题绘制时在目标区域内取样并考虑抗锯齿与设备像素比。窗口归属和系统输入还要在真实桌面环境验证。

早期源码依赖测量和拆分草图保存在[历史归档](../archive/app-architecture-baseline.md)。
