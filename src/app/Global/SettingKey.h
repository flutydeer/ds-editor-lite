#pragma once

#include <QObject>

// Identifies fields and actions within a settings page. These values are never serialized.
namespace Setting {
    Q_NAMESPACE
    enum class Key {
        UiLanguage, ProjectWindow, SingingLanguage, Lyric, NotePreview, FingerDraw, AutoRecovery,
        PackagePaths, GameDirectory, PitchModelPath, LibreSvipPath,
        DspxParamSemantics, DspxParamAutoDetect,

        Theme, ThemeMode, Font, NativeFrame, GraphicsBackend, GraphicsBackendEditable, GraphicsBackendHelp,
        Animation, Duration, Ghost, Time, Tempo, Meter, PageTurnAnimation, PageTurnRatio,

        Driver, Device, Buffer, Rate, HotPlug, Gain, Pan, Playhead, ReadAhead,
        CanSelectDevice, CanSelectBuffer, CanSelectRate, CanTest, HasControlPanel,
        Test, ControlPanel,

        Generator, Amplitude, Attack, Decay, Sustain, Release,

        Provider, Gpu, GpuVisible, GpuEnabled, GpuHelp, Sampling, Depth, Vocoder,
        Automatic, Lookahead, Smooth, Capacity, Timeout, CacheText, CanScan, CanClean,
        CacheFolder, CacheScan, CacheClean,

        Mcp, Rpc, Port, Level, Roots, McpEditable, RpcEditable, PortEditable, LevelEditable,
        McpHelp, RpcHelp, PortHelp, LevelHelp, RootsHelp, State, LastError, Summary,
        ToolStates, GroupStates, GroupTitles, CanImport, Randomize, Import,
        Stdio, HttpConfig, HttpEndpoint, RpcEndpoint, Description,

        Config, Logs, Dumps, EnableDiagnostics, ShowLogWindow, ShowTimelineDebugInfo,
        ShowClipDebugInfo, LogTouchEvents, EnablePanelDetach, HideMainMenuInWindow,
        AutoRecoveryRetentionDays, RecoveryFolder,

        StateTone
    };
    Q_ENUM_NS(Key)
}
