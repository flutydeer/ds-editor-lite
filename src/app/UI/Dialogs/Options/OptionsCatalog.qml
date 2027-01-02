pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

// Static presentation metadata for every options row. Pages supply only their
// control definitions through bind(), while search reads the same entries.
QtObject {
    id: catalog

    readonly property var pages: [
        {
            sections: [
                {
                    title: qsTranslate("OptionsCatalog", "Language and Font"),
                    rows: [
                        {name: "generalUiLanguage", label: qsTranslate("GeneralPage", "UI Language"),
                         help: qsTranslate("GeneralPage", "Language used by the application interface"),
                         aliases: ["语言", "界面语言", "界面", "language", "locale", "UI language"]},
                        {name: "appearanceFont", label: qsTranslate("AppearancePage", "Interface font"),
                         aliases: ["字体", "font", "字号", "family"]}
                    ]
                },
                {
                    title: qsTranslate("OptionsCatalog", "Theme"),
                    rows: [
                        {name: "appearanceTheme", label: qsTranslate("AppearancePage", "Color theme"),
                         aliases: ["主题", "皮肤", "theme", "配色", "color"]},
                        {name: "appearanceThemeMode", label: qsTranslate("AppearancePage", "Color mode"),
                         aliases: ["外观", "颜色主题", "颜色模式", "深浅", "跟随系统", "深色", "浅色",
                                   "appearance", "color mode", "light", "dark", "system"]}
                    ]
                },
                {
                    title: qsTranslate("OptionsCatalog", "Window and Rendering"),
                    rows: [
                        {name: "projectWindowMode", label: qsTranslate("GeneralPage", "When creating or opening a project"),
                         aliases: ["开窗", "工程窗口", "多窗口", "打开工程", "新建工程", "窗口模式", "project window", "new window"]},
                        {name: "appearanceNativeFrame", label: qsTranslate("AppearancePage", "Use native frame"),
                         restart: true,
                         aliases: ["边框", "标题栏", "窗口", "原生", "frame", "title bar"]},
                        {name: "appearanceGraphicsBackend", label: qsTranslate("AppearancePage", "Graphics rendering backend"),
                         help: qsTranslate("AppearancePage", "Try software rendering if the display looks wrong."),
                         restart: true,
                         aliases: ["渲染", "图形", "显卡", "软件渲染", "黑屏", "兼容", "画质", "render", "software", "opengl", "vulkan", "metal", "gpu"]}
                    ]
                },
                {
                    title: qsTranslate("AppearancePage", "Animation"),
                    rows: [
                        {name: "appearanceAnimationEnabled", label: qsTranslate("AppearancePage", "Enable animations"),
                         aliases: ["动画", "动效", "过渡", "animation", "transition"]},
                        {name: "appearanceAnimationTimeScale", label: qsTranslate("AppearancePage", "Duration scale"),
                         aliases: ["动画", "时长", "速度", "倍率", "动效", "duration", "speed"]}
                    ]
                },
                {
                    title: qsTranslate("GeneralPage", "DSPX Parameter Values"),
                    rows: [
                        {name: "dspxParamSemantics", label: qsTranslate("GeneralPage", "Parameter value semantics"),
                         help: qsTranslate("GeneralPage", "Choose how DSPX parameter values are loaded and saved. Compatible uses the application's original integer scales. Standard uses DiffScope's normalized scale. Values in the project model are not changed."),
                         aliases: ["dspx", "参数", "语义", "兼容", "标准", "parameter", "semantics", "compatible", "standard"]},
                        {name: "dspxParamAutoDetect", label: qsTranslate("GeneralPage", "Auto-detect when loading"),
                         help: qsTranslate("GeneralPage", "When a loaded file contains any parameter value outside the range of the original semantics, treat the file as using Standard semantics."),
                         aliases: ["dspx", "参数", "自动检测", "加载", "detect", "load", "parameter"]}
                    ]
                }
            ]
        },
        {
            sections: [
                {
                    title: qsTranslate("AppearancePage", "Piano Roll"),
                    rows: [
                        {name: "generalNotePreview", label: qsTranslate("OptionsCatalog", "Preview notes while editing"),
                         help: qsTranslate("OptionsCatalog", "Play the note through the MIDI synthesizer as you draw it, hold it or change its pitch."),
                         aliases: ["音符试听", "发声", "合成器", "绘制音符", "音高", "audition", "note preview"]},
                        {name: "appearanceGhostNotes", label: qsTranslate("AppearancePage", "Show notes from other tracks"),
                         help: qsTranslate("AppearancePage", "Displayed as thin bars for reference only"),
                         aliases: ["其他轨道", "幽灵音符", "参考", "钢琴卷帘", "其他轨", "ghost notes", "reference"]},
                        {name: "appearanceShowTimeLane", label: qsTranslate("AppearancePage", "Show time (s) track"),
                         aliases: ["时间轨", "时间轴", "秒", "轨道", "秒轨", "time lane", "seconds"]},
                        {name: "appearanceShowTempoLane", label: qsTranslate("AppearancePage", "Show tempo track"),
                         aliases: ["速度轨", "曲速", "tempo", "BPM", "轨道", "lane"]},
                        {name: "appearanceShowMeterLane", label: qsTranslate("AppearancePage", "Show time signature track"),
                         aliases: ["拍号", "节拍", "拍子", "轨道", "time signature", "meter", "lane"]}
                    ]
                },
                {
                    title: qsTranslate("OptionsCatalog", "New Notes"),
                    rows: [
                        {name: "generalSingingLanguage", label: qsTranslate("GeneralPage", "New Note Language"),
                         help: qsTranslate("GeneralPage", "Preselected for notes created in the piano roll and when importing. It is not applied to existing notes, and a note stays unspecified when its singer cannot use it."),
                         aliases: ["语种", "语言", "新建音符", "导入音符", "notes", "language", "phoneme"]},
                        {name: "generalDefaultLyric", label: qsTranslate("GeneralPage", "Default Lyric"),
                         help: qsTranslate("GeneralPage", "Placeholder lyric for new notes in the selected language."),
                         aliases: ["歌词", "占位歌词", "新音符", "歌词占位", "la", "lyric", "placeholder"]}
                    ]
                },
                {
                    title: qsTranslate("GeneralPage", "Pen and Touch"),
                    rows: [
                        {name: "generalDrawWithFinger", label: qsTranslate("GeneralPage", "Draw parameters with finger"),
                         help: qsTranslate("GeneralPage", "When off, a finger on the parameter panel or the piano roll's pitch tools only scrolls the timeline. Pen and mouse are unaffected."),
                         aliases: ["触摸", "触控", "手指", "笔", "绘制参数", "手势", "单指", "touch", "finger", "pen", "draw"]}
                    ]
                },
                {
                    title: qsTranslate("OptionsCatalog", "Auto Page Turn"),
                    rows: [
                        {name: "appearancePageTurnAnimation", label: qsTranslate("OptionsCatalog", "Page-turn animation"),
                         help: qsTranslate("OptionsCatalog", "Page turn eases to the next page. Page turn + scroll also drifts the view during playback and eases back to 20% of the view."),
                         aliases: ["翻页动画", "翻页", "滚动", "自动翻页", "page turn", "scroll", "flip", "animation"]},
                        {name: "appearancePageTurnRatio", label: qsTranslate("OptionsCatalog", "Page-turn ratio"),
                         help: qsTranslate("OptionsCatalog", "Percentage of the visible timeline the playhead reaches before the page turns."),
                         aliases: ["翻页比例", "触发位置", "翻页点", "80%", "90%", "100%", "page turn ratio", "trigger"]}
                    ]
                }
            ]
        },
        {
            sections: [
                {
                    title: qsTranslate("AudioPage", "Audio Driver and Device"),
                    rows: [
                        {name: "audioDriver", label: ControlStyle.mnemonicText(qsTranslate("AudioPage", "Audio d&river")),
                         aliases: ["驱动", "声卡", "音频输出", "driver", "wasapi", "asio"]},
                        {name: "audioOutput", label: ControlStyle.mnemonicText(qsTranslate("AudioPage", "Audio &device")),
                         aliases: ["设备", "输出设备", "耳机", "扬声器", "声卡", "device", "output", "speaker", "headphones"]},
                        {name: "audioBufferSize", label: ControlStyle.mnemonicText(qsTranslate("AudioPage", "&Buffer size")),
                         aliases: ["缓冲", "延迟", "buffer", "缓冲大小", "latency"]},
                        {name: "audioSampleRate", label: ControlStyle.mnemonicText(qsTranslate("AudioPage", "&Sample rate")),
                         aliases: ["采样", "rate", "采样率", "sample rate"]},
                        {name: "audioHotPlugMode", label: ControlStyle.mnemonicText(qsTranslate("AudioPage", "&Hot plug notification")),
                         aliases: ["热插拔", "设备通知", "拔掉", "拔耳机", "hot plug", "hotplug"]},
                        {name: "audioDeviceGain", label: ControlStyle.mnemonicText(qsTranslate("AudioPage", "Device &Gain (dB)")),
                         aliases: ["增益", "音量", "响度", "gain", "volume"]},
                        {name: "audioDevicePan", label: ControlStyle.mnemonicText(qsTranslate("AudioPage", "Device &Pan")),
                         aliases: ["声像", "左右", "平衡", "pan", "balance"]}
                    ]
                },
                {
                    title: qsTranslate("AudioPage", "Playback"),
                    rows: [
                        {name: "audioPlayheadBehavior", label: qsTranslate("AudioPage", "Playhead behavior"),
                         aliases: ["播放头", "停止", "回放", "播放位置", "播放", "playhead", "playback"]}
                    ]
                },
                {
                    title: qsTranslate("AudioPage", "File Caching"),
                    rows: [
                        {name: "audioFileReadAhead", label: ControlStyle.mnemonicText(qsTranslate("AudioPage", "&File reading buffer size (samples)")),
                         aliases: ["文件缓存", "读取", "缓冲", "采样数", "文件缓冲", "read ahead", "buffer"]}
                    ]
                }
            ]
        },
        {
            sections: [
                {
                    title: qsTranslate("MidiPage", "MIDI Input"),
                    rows: [
                        {name: "midiDevice", label: ControlStyle.mnemonicText(qsTranslate("MidiPage", "&Device")),
                         aliases: ["MIDI 输入", "键盘", "控制器", "输入设备", "midi 键盘", "midi device", "input"]}
                    ]
                },
                {
                    title: qsTranslate("MidiPage", "Synthesizer"),
                    rows: [
                        {name: "midiSynthesizer", label: qsTranslate("MidiPage", "Synthesizer"),
                         aliases: ["MIDI 合成器", "合成器", "波形", "正弦波", "方波", "三角波", "锯齿波", "包络", "ADSR", "起音", "衰减", "持续", "释音", "振幅", "复音", "synthesizer", "synth", "waveform", "envelope"]}
                    ]
                },
                {
                    title: "",
                    rows: [
                        {name: "midiKeyboard", label: qsTranslate("MidiPage", "Preview Keyboard"),
                         aliases: ["键盘", "试听", "预览键盘", "琴键", "piano", "keyboard", "preview"]}
                    ]
                }
            ]
        },
        {
            sections: [
                {
                    title: qsTranslate("OptionsCatalog", "Device and Compatibility"),
                    rows: [
                        {name: "inferenceExecutionProvider", label: qsTranslate("InferencePage", "Execution Provider"),
                         help: qsTranslate("InferencePage", "Choose the compute backend used for inference."),
                         restart: true,
                         aliases: ["EP", "执行器", "设备", "GPU", "推理设备", "DirectML", "CUDA", "CPU", "provider", "device"]},
                        {name: "inferenceDevice", label: qsTranslate("InferencePage", "GPU"),
                         help: qsTranslate("InferencePage", "GPUs with less than %L1 GiB VRAM are hidden").replace("%L1", "1"),
                         hideWhenNoGpu: true,
                         restart: true,
                         aliases: ["显卡", "显存", "GPU", "设备", "graphics card", "video memory", "vram"]},
                        {name: "inferenceRunVocoderOnCpu", label: qsTranslate("InferencePage", "Run Vocoder on CPU"),
                         help: qsTranslate("InferencePage", "For compatibility with legacy vocoders"),
                         restart: true,
                         aliases: ["声码器", "Vocoder", "CPU", "兼容", "旧版", "legacy"]}
                    ]
                },
                {
                    title: qsTranslate("OptionsCatalog", "Generation Quality"),
                    rows: [
                        {name: "inferenceSamplingSteps", label: qsTranslate("InferencePage", "Sampling Steps"),
                         aliases: ["采样", "步数", "生成质量", "steps", "质量", "推理质量", "sampling"]},
                        {name: "inferenceDepth", label: qsTranslate("InferencePage", "Depth"),
                         aliases: ["生成深度", "质量", "depth"]},
                        {name: "inferencePitchSmooth", label: qsTranslate("InferencePage", "Pitch Smooth Kernel Size"),
                         help: qsTranslate("InferencePage", "Smooth the pitch curve with a sinusoidal kernel"),
                         aliases: ["音高", "平滑", "后处理", "smooth", "音高曲线", "pitch"]}
                    ]
                },
                {
                    title: qsTranslate("OptionsCatalog", "Inference during Playback"),
                    rows: [
                        {name: "inferenceAutoStart", label: qsTranslate("InferencePage", "Auto Start Infer"),
                         aliases: ["自动推理", "自动启动", "播放", "预取", "auto start", "automatic"]},
                        {name: "inferenceLookahead", label: qsTranslate("InferencePage", "Playback Lookahead Window"),
                         help: qsTranslate("InferencePage", "Only infer pieces within the lookahead window ahead of the playhead. Effective when Auto Start Infer is off"),
                         aliases: ["前瞻", "预取", "播放", "lookahead", "window"]}
                    ]
                },
                {
                    title: qsTranslate("InferencePage", "Singer Session Retention"),
                    rows: [
                        {name: "inferenceSingerCapacity", label: qsTranslate("InferencePage", "Capacity"),
                         help: qsTranslate("InferencePage", "Maximum number of selected singers kept ready"),
                         aliases: ["歌手", "会话", "内存", "容量", "保持", "singer", "session", "cache"]},
                        {name: "inferenceSingerTimeout", label: qsTranslate("InferencePage", "Idle Timeout"),
                         help: qsTranslate("InferencePage", "Release an unused selected singer after this duration"),
                         aliases: ["歌手", "会话", "超时", "释放", "内存", "保持", "singer", "session", "timeout", "idle"]}
                    ]
                }
            ]
        },
        {
            sections: [
                {
                    title: qsTranslate("OptionsCatalog", "Model Files"),
                    rows: [
                        {name: "generalGameDirectory", label: qsTranslate("GeneralPage", "Game Model Dir"),
                         aliases: ["模型", "模型目录", "GAME", "路径", "目录", "模型路径", "model", "directory", "folder"]},
                        {name: "generalPitchModelPath", label: qsTranslate("GeneralPage", "Rmvpe Model Path"),
                         aliases: ["模型", "音高", "RMVPE", "路径", "onnx", "模型路径", "pitch", "model", "path"]}
                    ]
                },
                {
                    title: qsTranslate("OptionsCatalog", "External Tools"),
                    rows: [
                        {name: "generalLibreSvipPath", label: qsTranslate("GeneralPage", "LibreSVIP CLI"),
                         aliases: ["LibreSVIP", "libresvip-cli", "命令行", "CLI", "外部工具", "转换", "格式", "导入", "路径", "exe", "command line", "external tool", "convert", "format", "import"]}
                    ]
                },
                {
                    title: qsTranslate("OptionsCatalog", "Voicebank Locations"),
                    rows: [
                        {name: "generalPackagePaths", label: qsTranslate("GeneralPage", "Package Search Paths"),
                         help: qsTranslate("GeneralPage", "Voicebanks and packages are scanned in these folders on startup."),
                         restart: true,
                         aliases: ["声库", "包", "搜索路径", "扫描", "目录", "声库位置", "声库路径", "voicebank", "packages", "search path"]}
                    ]
                },
                {
                    title: qsTranslate("OptionsCatalog", "Automatic Recovery"),
                    rows: [
                        {name: "generalAutoRecovery", label: qsTranslate("GeneralPage", "Enable automatic recovery"),
                         help: qsTranslate("GeneralPage", "Unsaved changes are backed up periodically and can be restored after the application closes unexpectedly."),
                         aliases: ["自动恢复", "自动保存", "备份", "崩溃", "恢复", "未保存", "recovery", "autosave", "backup"]},
                        {name: "developerRecoveryRetention", label: qsTranslate("DeveloperPage", "Keep unhandled backups"),
                         help: qsTranslate("DeveloperPage", "Backups of documents that were not closed normally are kept this long. Entries you handle in the recovery dialog are deleted immediately."),
                         aliases: ["备份", "保留", "保留时长", "自动保存", "恢复", "清理备份", "retention", "days", "backup"]},
                        {name: "developerRecoveryFolder", label: qsTranslate("DeveloperPage", "Backup Folder"),
                         help: qsTranslate("DeveloperPage", "Backups of documents that were not closed normally are stored here."),
                         aliases: ["备份", "目录", "文件夹", "恢复", "路径", "自动保存", "backup", "folder"]}
                    ]
                },
                {
                    title: qsTranslate("InferencePage", "Cache"),
                    rows: [
                        {name: "inferenceCacheFolder", label: qsTranslate("InferencePage", "Cache Directory"),
                         help: qsTranslate("InferencePage", "Temporary cache files generated by inference are stored here."),
                         aliases: ["缓存", "目录", "空间", "路径", "清理", "推理缓存", "cache", "folder"]},
                        {name: "inferenceCacheActions", label: qsTranslate("InferencePage", "Cache Size"),
                         aliases: ["缓存", "清理", "大小", "空间", "刷新", "占用", "推理缓存", "cache", "size", "clean", "refresh"]}
                    ]
                }
            ]
        },
        {
            sections: [
                {
                    title: qsTranslate("AutomationPage", "Local Server"),
                    rows: [
                        {name: "automationRuntimeState", label: qsTranslate("AutomationPage", "Runtime Status"),
                         aliases: ["状态", "运行", "服务器", "自动化", "runtime", "status", "server"]},
                        {name: "automationLastError", label: qsTranslate("AutomationPage", "Last Error"),
                         hideWhenEmpty: true,
                         aliases: ["错误", "状态", "最近错误", "error", "last error", "failed"]},
                        {name: "automationMcpEnabled", label: qsTranslate("AutomationPage", "Enable MCP Server"),
                         help: qsTranslate("AutomationPage", "Start an MCP server on this machine so external clients can connect and operate the editor."),
                         aliases: ["MCP", "服务器", "自动化", "AI", "外部", "连接", "server", "client"]},
                        {name: "automationRpcEnabled", label: qsTranslate("AutomationPage", "Enable JSON-RPC Server"),
                         help: qsTranslate("AutomationPage", "Start a JSON-RPC server on this machine to call automation APIs directly."),
                         aliases: ["JSON-RPC", "RPC", "服务器", "自动化", "接口", "连接", "server", "client"]},
                        {name: "automationPortRow", label: qsTranslate("AutomationPage", "Control Port"),
                         help: qsTranslate("AutomationPage", "Local port the server listens on."),
                         aliases: ["端口", "port", "网络", "控制"]}
                    ]
                },
                {
                    title: qsTranslate("OptionsCatalog", "Client Connections"),
                    rows: [
                        {name: "automationStdioConfigurationCopyButton", label: qsTranslate("AutomationPage", "STDIO Connector"),
                         help: qsTranslate("AutomationPage", "Starts the client and discovers this editor through standard input and output."),
                         aliases: ["STDIO", "连接", "配置", "客户端", "MCP", "connector", "client"]},
                        {name: "automationHTTP", label: qsTranslate("AutomationPage", "Streamable HTTP"),
                         help: qsTranslate("AutomationPage", "Connects directly to the editor's configured MCP endpoint"),
                         aliases: ["HTTP", "连接", "端点", "MCP", "客户端", "endpoint"]},
                        {name: "automationJSONRPC", label: qsTranslate("AutomationPage", "JSON-RPC"),
                         help: qsTranslate("AutomationPage", "Call automation methods directly, with an OpenRPC API description"),
                         aliases: ["JSON-RPC", "RPC", "连接", "接口", "OpenRPC", "端点", "客户端", "endpoint"]}
                    ]
                },
                {
                    title: qsTranslate("AutomationPage", "Access Control"),
                    rows: [
                        {name: "automationControlLevel", label: qsTranslate("AutomationPage", "Control Level"),
                         help: qsTranslate("AutomationPage", "Determines which tools clients can access"),
                         aliases: ["层级", "权限", "访问", "工具", "级别", "L1", "L2", "L3", "access", "permission"]},
                        {name: "automationCustomToolset", label: qsTranslate("AutomationPage", "Custom Toolset"),
                         help: qsTranslate("AutomationPage", "Choose which public tools are available to clients individually."),
                         aliases: ["工具集", "自定义", "权限", "工具", "导入", "toolset", "tools", "custom"]},
                        {name: "automationAccessRoots", label: qsTranslate("AutomationPage", "File Access Permissions"),
                         help: qsTranslate("AutomationPage", "Limits automation file access, such as opening, importing, saving, and exporting, to the listed folders"),
                         aliases: ["文件访问", "权限", "目录", "自动化", "沙箱", "读取", "保存", "根目录", "file access", "roots", "sandbox"]}
                    ]
                }
            ]
        },
        {
            sections: [
                {
                    title: qsTranslate("DeveloperPage", "App Data"),
                    rows: [
                        {name: "developerConfig", label: qsTranslate("DeveloperPage", "Config File"),
                         aliases: ["配置", "设置文件", "路径", "应用数据", "config", "settings"]},
                        {name: "developerLogs", label: qsTranslate("DeveloperPage", "Log Folder"),
                         aliases: ["日志", "目录", "应用数据", "排错", "log", "folder"]},
                        {name: "developerDumps", label: qsTranslate("DeveloperPage", "Dump Folder"),
                         aliases: ["转储", "dump", "崩溃", "目录", "应用数据", "crash"]}
                    ]
                },
                {
                    title: qsTranslate("DeveloperPage", "Diagnostics"),
                    rows: [
                        {name: "developerDiagnostics", label: qsTranslate("DeveloperPage", "Enable diagnostic output"),
                         help: qsTranslate("DeveloperPage", "Print event loop performance statistics to debug output"),
                         aliases: ["诊断", "性能", "事件循环", "调试", "日志", "diagnostic", "performance"]},
                        {name: "developerLogWindow", label: qsTranslate("DeveloperPage", "Show log window"),
                         help: qsTranslate("DeveloperPage", "Open a standalone window that shows application logs with level, tag and text filters"),
                         aliases: ["日志窗口", "日志", "调试", "诊断", "log window"]},
                        {name: "developerTimelineOverlay", label: qsTranslate("DeveloperPage", "Show timeline debug overlay"),
                         help: qsTranslate("DeveloperPage", "Display piece boundaries and range overlays on the timeline"),
                         aliases: ["时间线", "叠加层", "调试", "边界", "诊断", "timeline", "overlay"]},
                        {name: "developerClipInfo", label: qsTranslate("DeveloperPage", "Show clip debug info"),
                         help: qsTranslate("DeveloperPage", "Display clip ID and detailed time info on track clips"),
                         aliases: ["剪辑", "调试", "ID", "信息", "诊断", "clip", "debug"]},
                        {name: "developerLogTouch", label: qsTranslate("DeveloperPage", "Log touch events"),
                         help: qsTranslate("DeveloperPage", "Record every touch event the editor receives, with point states and gesture phase. Filter the log window by the EditorTouchController tag"),
                         aliases: ["触摸", "触控", "日志", "手势", "调试", "touch", "gesture"]}
                    ]
                },
                {
                    title: qsTranslate("DeveloperPage", "Experimental"),
                    rows: [
                        {name: "developerDetachPanels", label: qsTranslate("DeveloperPage", "Enable panel detach"),
                         help: qsTranslate("DeveloperPage", "Show the detach button on panel title bars to separate panels into standalone windows"),
                         aliases: ["面板", "分离", "独立窗口", "实验性", "布局", "panel", "detach", "experimental"]},
                        {name: "developerHideMainMenuInWindow", label: qsTranslate("DeveloperPage", "Hide the main menu bar in the window"),
                         help: qsTranslate("DeveloperPage", "Drop the menu bar section from the title bar to preview the macOS chrome, where the menu lives in the system menu bar"),
                         aliases: ["菜单", "标题栏", "隐藏", "macOS", "实验性", "外观", "menu", "title bar"]}
                    ]
                },
                {
                    title: qsTranslate("DeveloperPage", "Inference Engine State"),
                    rows: [
                        {name: "developerEngineState", label: qsTranslate("DeveloperPage", "Inference Engine State"),
                         aliases: ["引擎", "推理引擎", "状态", "诊断", "插件", "已加载的歌手", "只读", "engine", "read only"]}
                    ]
                }
            ]
        }
    ]

    readonly property var _rows: {
        const result = {}
        for (let pageIndex = 0; pageIndex < pages.length; ++pageIndex) {
            const page = pages[pageIndex]
            for (let sectionIndex = 0; sectionIndex < page.sections.length; ++sectionIndex) {
                const section = page.sections[sectionIndex]
                for (let rowIndex = 0; rowIndex < section.rows.length; ++rowIndex) {
                    const row = section.rows[rowIndex]
                    result[row.name] = row
                }
            }
        }
        return result
    }

    function row(name) {
        return _rows[name]
    }

    // Merges the catalog presentation metadata with each page's control definitions.
    // Section order and row order always come from the catalog.
    function bind(pageIndex, definitions) {
        const page = pages[pageIndex]
        if (!page)
            return []
        const sections = []
        for (let sectionIndex = 0; sectionIndex < page.sections.length; ++sectionIndex) {
            const section = page.sections[sectionIndex]
            const definition = (definitions && definitions[sectionIndex]) || {}
            const controls = definition.rows || {}
            const rows = []
            for (let rowIndex = 0; rowIndex < section.rows.length; ++rowIndex) {
                const meta = section.rows[rowIndex]
                const control = controls[meta.name]
                if (!control) {
                    console.warn("OptionsCatalog: missing control definition for", meta.name)
                    continue
                }
                rows.push(Object.assign({}, meta, control))
            }
            sections.push({title: section.title, header: definition.header || null, rows: rows})
        }
        return sections
    }

    // Returns matching rows ordered by relevance. Grouping uses the first
    // occurrence of each page, so page groups also follow their best match.
    function search(query, context) {
        const text = String(query || "").trim().toLocaleLowerCase()
        if (!text)
            return []
        const tokens = text.split(/\s+/).filter(Boolean)
        const state = context || ({})
        const hits = []
        let order = 0
        for (let pageIndex = 0; pageIndex < pages.length; ++pageIndex) {
            const sections = pages[pageIndex].sections
            for (let sectionIndex = 0; sectionIndex < sections.length; ++sectionIndex) {
                const section = sections[sectionIndex]
                const sectionTitle = section.title || ""
                const sectionText = sectionTitle.toLocaleLowerCase()
                for (let rowIndex = 0; rowIndex < section.rows.length; ++rowIndex) {
                    const row = section.rows[rowIndex]
                    const originalOrder = order++
                    if (row.hideWhenEmpty && !state.hasAutomationError)
                        continue
                    if (row.hideWhenNoGpu && !state.hasGpu)
                        continue
                    const label = row.label || ""
                    const help = typeof row.help === "function" ? row.help() : (row.help || "")
                    const labelText = label.toLocaleLowerCase()
                    const helpText = String(help).toLocaleLowerCase()
                    const aliasList = (row.aliases || []).map(alias => String(alias).toLocaleLowerCase())
                    const aliasText = aliasList.join(" ")
                    const restartText = row.restart
                        ? qsTranslate("SettingsRow", "Takes effect after restart").toLocaleLowerCase()
                        : ""
                    const combined = [labelText, helpText, aliasText, sectionText, restartText].join(" ")
                    if (!tokens.every(token => combined.includes(token)))
                        continue
                    let score = 5
                    if (tokens.every(token => labelText.includes(token)))
                        score = 0
                    else if (label.length >= 2 && text.includes(labelText))
                        score = 0
                    else if (tokens.every(token => aliasText.includes(token)))
                        score = 1
                    else if (aliasList.some(alias => alias.length >= 2 && text.includes(alias)))
                        score = 1
                    else if (tokens.every(token => sectionText.includes(token)))
                        score = 2
                    else if (tokens.every(token => helpText.includes(token)))
                        score = 3
                    hits.push({
                        pageIndex: pageIndex,
                        name: row.name,
                        label: label,
                        help: help,
                        sectionTitle: sectionTitle,
                        score: score,
                        order: originalOrder
                    })
                }
            }
        }
        hits.sort((a, b) => a.score - b.score || a.order - b.order)
        return hits
    }
}
