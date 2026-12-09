# 跨平台 UI 截图画册

Windows、macOS 和 Linux 的 CI 在本平台单元测试通过后，运行独立截图步骤。截图直接使用本次构建的程序和 GUI 测试夹具，分别启动浅色、深色进程，不改变普通测试的主题或用户的持久化设置。

## 布局与范围

总览按项目与工作区、轨道与时间线、音符与音高、歌词与发音、音色与混音、音频与工程导入导出、软件包与资源、偏好设置、任务与诊断等 UI 模块分类。每个标题独占一行，各分类独立在 5120 像素最大宽度内按截图实际显示宽度自然换行，不限制每行张数，也不以画布高度或宽高比决定排布。同排截图在图片区域内纵向居中，每张图的图注紧跟该图底部。分类向下叠加，最终宽度由实际内容最右边界与边距决定，高度自然增长。每张图配图注，不加横线或分类说明。小窗口不强制放大，原图保留原始分辨率。

画册包含两种主窗边框、编辑器面板、弹层、设置页和独立窗体的实际截图。编辑场景打开时间码弹层、剪辑行内重命名和音符语言菜单，并分别在轨道窗和钢琴卷帘中显示秒数标尺。MIDI 预览键盘另有一张完整图。系统文件选择器、全局菜单及异常情况下才出现的系统提示不在范围内。尚无内容的 Help 页只使用页面名称作图注。

工程与工作区从实际的新建、打开、关闭和退出流程采集对话框。多文件打开示例展示勾选“记住我的选择”后的界面，多工程退出示例展示保存确认中的工程名和进度。窗口偏好随常规设置整页展示。

截图夹具展示轨道静音与独奏、混音增益与声像、起伏的原始生成层和手绘参数、Linear/Hermite/None 锚点插值、搜索匹配结果，以及歌词输入与规则测试结果。任务列表同时展示两个工程各自的任务，导出窗口展示进度、完成结果和失败原因。参数与任务状态使用确定性测试数据，通过实际模型和控件渲染，不依赖外部推理服务。截图按不同视觉样式和有意义的状态组织，不逐个枚举编辑工具。钢琴窗保留音符编辑、手绘音高和锚点音高三种显示样式。参数面板在同一张图中展示原始生成层、手绘曲线及 Linear/Hermite/None 锚点插值，不重复仅按钮高亮不同的画面。搜索和量化对话框也不因父窗口不同而重复截图。浅色汇总画布使用冷灰底色，深色使用较亮的蓝灰，保留原始截图及系统阴影，不额外绘制窗框。

生成参数在音高修改触发的推理完成后填入，并在截图前校验其实际曲线值，避免被异步默认结果覆盖。钢琴窗和参数面板同图展示，另有音高与参数变换工具的范围边界、过渡区域和百分比手柄。不支持参数提示、启用动态音色融合提示和融合曲线使用真实界面状态。轨道同时展示 L/R 声像、自然顺序配色和其他轨道的背景音符。

## 系统窗体捕获

- macOS 14.4+ 使用 ScreenCaptureKit 的本进程窗口接口和 SCScreenshotManager，保留系统合成的真实圆角、阴影和透明背景。只枚举本进程窗口，不申请屏幕录制权限。服务不可用或 3 秒超时时回退 AppKit frame 缓存并明确记录，不能保证回退图含真实阴影。
- Windows 优先使用 QScreen 读取目标窗体周围的实际桌面像素。CI 的同进程背景窗覆盖截图区域，目标置前，预留阴影空间并检查屏幕边界和窗口堆叠。Editing workspace 的原图按 DWM 可见窗框裁切，保留窗框并去除外侧桌面留边。屏幕尺寸或遮挡不允许时，使用 PrintWindow 保留真实系统非客户区，以 Qt 从同一窗体读取的画面替换客户区，并校验像素尺寸及窗体几何。该混合来源在清单中单独标注，不保证 DWM 阴影。GitHub hosted runner 为 Windows Server，虚拟机可能没有 Windows 11 的圆角效果，截图不补画系统没有提供的效果。
- Linux 使用独立 Xvfb 和 Openbox，不启动额外合成器。浅色使用 Clearlooks 装饰，深色使用 Onyx 装饰。截图包含该环境真实绘制的标题栏和边框，不添加该环境没有的阴影或圆角，不代表所有 Linux 桌面。Wayland 不走无提示桌面读取路径。
- Qt Quick 面板和弹层从其所在的 QQuickWindow 截取可见区域。

Windows/X11 桌面读取只在 LITE_SCREENSHOT_DESKTOP_CAPTURE=1 时启用，面向独立 CI 桌面。桌面捕获及可用的原生窗框捕获均不可用时，明确回退 Qt 客户区截图。不要在含个人信息或其他应用窗口的桌面上开启该选项。

`captureMethod` 记录每张图实际使用的采集方式。使用静态基准采集时，脚本按主题、模块和场景从基准目录的 `catalog.json` 选择相同的采集范围。Windows 分别重现桌面截图或 PrintWindow 窗框加 Qt 客户区。X11 基准里只有 Qt 客户区的场景也按客户区重拍。macOS 的 ScreenCaptureKit 基准使用原生过滤器报告的大小、缩放和每边 64 点的透明阴影空间。指定来源不可用时，采集会报告失败。主编辑区、分离窗、填词窗、任务窗和资源检查窗在拍摄前按基准夹具设置窗体大小。客户区与窗框尺寸可结合清单中的 `contentsRect`、`frameMargins` 和 `devicePixelRatio` 核对。

## 产物包

Tests 工作流沿用测试诊断产物的命名风格，上传 `<triplet>-ui-screenshots-<run_id>-<run_attempt>`，其中 triplet 为 arm64-osx、x64-windows 或 x64-linux。每个平台目录都有 capture.json，包含操作系统版本、已完成主题和完整性状态。其 light/、dark/ 子目录包含：

- ui-review.png：全部模块的合成总览。
- ui-review.json：实际主题、模块、图注、原图路径、捕获来源、原始尺寸与排版坐标。
- modules/01-workspace/ 至 modules/09-diagnostics/：按模块收纳每张原图及该模块的 review.png。
- modules/01-workspace/title-bar-*.json：主窗主题、边框和几何报告。
- diagnostics/：运行、画册验证及 Linux 窗管日志。

`comparison.json` 与 `differences/` 保留迁移前静态截图与当前截图的原始配对和差图。脚本将对应平台的基准包解压到产物的 `reference/` 目录。`pixel-review/review.md` 将尺寸变化、采集来源变化和可直接对照的像素差异列在前面。配对保留两张原图的像素尺寸。同尺寸、同采集范围的截图按连片像素统计，报告附原图坐标及标注差图。少量孤立差异保留统计，供人工判断。新增场景列出当前原图。

平台目录中的 `size-review.csv` 按正式图库编号列出两个主题的每张原图、冻结基准和当前 PNG 的宽高、状态与原因。CI 在两套主题采集结束后汇总，缺失、无法读取或有未解释尺寸差异的基准场景会使截图检查失败。CI 实测过的系统窗框变化及其来源见[界面像素基准](../../src/tests/TestApplicationGui/references/workspace/README.md)。

四个代表性 Dialog 的正文必须保留对应主题的基准背景色，分别为「About」「Unsaved project confirmation」「Edit tempo」和「Restart prompt」。验证从该主题的「About」原图取正文主色，并对各图的正文内区核验颜色覆盖。窗口边框来源或尺寸改变时仍检查正文颜色。其他配对的视觉差异可在报告中审阅，漏图、错配或损坏会使验证失败。

截图步骤失败也会上传已产生的文件和诊断。`capture.json` 的 `complete=false` 表示捕获或验证未成功，`failedVerification` 记录未通过验证的主题。

## 本地复现

先完成项目的标准构建和单元测试，并安装截图对照依赖。实际采集在独立桌面执行。

```bash
python -m pip install -r scripts/ci/ui-gallery-requirements.txt
python scripts/ci/capture-ui-gallery.py --build-dir build/Tests --output build/ui-screenshots --qt-dir /path/to/Qt
```

本地检查编辑器时可追加 `--profile-editors`。每个主题的 `editor-canvases/quick/` 保存按实际桌面缩放和窗口尺寸绘制的轨道、音符、音高锚点、键盘和音频波形。`viewports.json` 记录时间范围、设备像素比、图像尺寸和图形 API。键盘另外按基准客户区尺寸与 100% 缩放绘制，`editor-canvases/keyboard-comparison/` 保存原图、差图及最大 RGB 通道差超过 8 的像素数。

Linux 需要安装 Xvfb、xauth、Openbox，运行：

```bash
xvfb-run -a -s '-screen 0 2560x1600x24' python scripts/ci/capture-ui-gallery.py --build-dir build/Coverage --output build/ui-screenshots --qt-dir /path/to/Qt
```

脚本为整次主窗采集创建独立的临时配置目录。每个主题依次启动系统边框和无边框的主窗，拍摄后通过正常退出流程保存窗口几何，下一次启动从该配置恢复。各主题的其他场景由 TestApplicationGui 的 captureUiGallery 采集。

环境变量：LITE_CAPTURE_THEME 为 light/dark，主程序复用 DS_EDITOR_THEME=lite-light/lite-dark。LITE_CHROME_CAPTURE 指定主窗产物目录，LITE_FORCE_NATIVE_FRAME=1/0 仅覆盖当次边框，LITE_UI_GALLERY 指定画册目录。LITE_CHROME_CAPTURE_DELAY_MS 默认 6000 ms。

验证单套产物：

```bash
python scripts/ci/verify-ui-gallery.py build/ui-screenshots/macos/light --theme light
```

可直接用产物中的静态基准重做像素对照。例如，以下命令复核 Windows 的浅色画册。

```bash
python scripts/ci/verify-ui-gallery.py build/ui-screenshots/windows/light --reference build/ui-screenshots/windows/reference/light --require-capture-match --pixel-review-dir build/pixel-review/light
```

如有同一环境采集的另一套完整画册，可用 `--compare-gallery` 指向含 `ui-review.json` 的主题目录。如果两套画册都记录了客户区原图，`clients/review.md` 还按实际客户区采集方式提供独立对照。

截图、文件写入或合成失败时停止捕获。像素验证失败时保留该主题的报告，并继续采集另一主题。通用布局验证依据实际产物检查 PNG、主题、分类归档、独占行标题、居中流式布局、图注位置和图块重叠。真实性、状态及文字可读性仍需要结合原图审阅。macOS 无边框主窗的 contentsRect、titleBarRect 和 frameMargins 顶边为 0，系统截图中的透明像素或真实阴影不属于额外布局留白。

## 生成人工核验图

安装上面的 Pillow 依赖即可从现有截图生成核验材料。输入支持 PNG、JPEG、WebP 等单帧图像。单张模式输出一张三栏 PNG，从左到右依次为旧版、新版和像素差异图。

```bash
python scripts/ci/make-ui-diff.py old.png new.png -o build/review/export.png
```

批量模式接受两棵截图目录。仓库图库从 `catalog.json` 或 `ui-review.json` 读取单张原图，按平台、主题、模块和场景配对。普通截图目录按相对路径配对，跳过画册总览 `ui-review.png` 和模块拼图 `review.png`。以下命令同时处理 Windows 的深色和浅色截图。

```bash
python scripts/ci/make-ui-diff.py build/ui-screenshots/windows/reference build/ui-screenshots/windows -o build/review/windows --old-label main --new-label qt-quick
```

用浏览器打开输出目录的 `index.html`，默认按重叠区内的差异像素总数降序排列，也可切换为按最大色差降序。两项指标互为并列时的第二排序依据。可筛选平台、主题和最大色差上限，勾选「只看有差异的场景」后点开核验图。仅在一版出现的场景可查看该侧原图。`review.json` 记录输入文件、采集方式、指标和标注矩形的左、上、右、下像素坐标，两端均包含在内。矩形可以延伸到原图外的留白。`sheets/` 保留能独立发送的 PNG。

两张原图都按左上角对齐并保留原始像素。色差 Δ 取预乘 RGB 和透明度四个通道绝对差的最大值，范围为 0 至 255。完全透明像素中隐藏的 RGB 不计入差异。图中标注重叠区内的差异像素数、占比、最大 Δ、平均 Δ 和均方根 Δ。两图尺寸不同时，右图用斜线标出仅一侧有原图的面积，并分别给出像素数，两图都未覆盖的空角保留灰底。采集方式不一致时，图中还列出两侧的来源。

右图使用全组统一的黑白对数色阶。相对亮度等于 `ln(1 + Δ) / ln(256)`，按 sRGB 编码写入 PNG，Δ 为 0 时显示纯黑，Δ 为 255 时显示纯白。图上的连续色条可用来对应数值。两侧原图使用相同的玫红矩形，框线与内容之间留白，单像素变化也有至少 17 × 17 像素的框。相交的框线合并为更大的矩形。大框内部还有独立变化时，保留互不接触的小框，方便定位。默认连 1 级色差也会圈出。使用 `--threshold N` 可只标注色差超过 N 的区域，右图和指标始终保留完整色差。
