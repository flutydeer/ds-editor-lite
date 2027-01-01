# Windows 安装包

本目录提供 DS Editor Lite Windows x64 DirectML 安装包和便携版的构建入口。

## 前置条件

- 安装带 x64 C++ 工具链的 Visual Studio 和 Qt 6 MSVC 64-bit。脚本会自动探测并初始化环境。
- 安装 Inno Setup 7，或通过 `-InnoSetupPath` 传入 `ISCC.exe` 的完整路径。
- 安装和卸载界面使用 Inno Setup 7 的动态外观，自动跟随 Windows 深色或浅色主题。
- 从微软官方获取 Visual C++ Redistributable x64 安装程序，保存在仓库外。

默认（DML）安装包使用默认 vcpkg manifest，不启用 `cuda12` feature；CUDA 包通过
`-EnableCuda` 由脚本统一追加该 feature（见下文「CUDA flavor」一节）。

## 构建

推荐使用环境变量保存 VC Redist 路径：

```powershell
$env:VC_REDIST_X64 = "D:\SDK\VC_redist\VC_redist.x64.exe"
.\packaging\windows\build-installer.ps1
```

只检查依赖，不执行构建：

```powershell
.\packaging\windows\build-installer.ps1 -CheckPrerequisites
```

也可以显式传入路径和输出目录：

```powershell
.\packaging\windows\build-installer.ps1 `
  -VcRedistPath "D:\SDK\VC_redist\VC_redist.x64.exe" `
  -StageDir dist\stage\dml `
  -OutputDir dist\installer `
  -InnoSetupPath "C:\Program Files\Inno Setup 7\ISCC.exe"
```

`-NoBuild` 复用已有 staging，仅重新生成安装包。`-SkipVcpkgInstall` 跳过 vcpkg
依赖同步，只有在本地依赖已经与 manifest 一致时才应使用。

产物位置：

```text
dist\installer\DsEditorLite-<version>-win-x64-dml-internal.exe
```

默认安装目录：

```text
C:\Program Files\OpenVPI\DS Editor Lite
```

## 构建流程

1. 自动初始化 Visual Studio x64 和 Qt 环境。
2. 从 `scripts\vcpkg-manifest` 安装默认 DML 依赖。
3. 配置并构建 `package-dml-release` CMake preset。
4. 通过 CMake install 写入 `dist\stage\dml`。
5. 校验 Qt 插件、应用资源、FillLyric 配置、synthrt 插件和 G2P 数据。
6. 仅将 staging 的 `bin` 目录交给 Inno Setup 7，排除头文件、导入库和 CMake 包文件。
7. 输出安装包路径和 SHA-256。

## 便携版（zip）

`package-dml-portable` preset（RelWithDebInfo）配合
`packaging\windows\build-portable.ps1` 一次产出运行包和独立的调试符号包。
运行包不含 PDB，可直接解压运行。符号包只含 PDB，用于排查崩溃和调试。

```powershell
.\packaging\windows\build-portable.ps1
```

或复用已有构建产物、只重新打包：

```powershell
.\packaging\windows\build-portable.ps1 -NoBuild
```

特性：

- 运行包基于 CMake install 后的 staging 生成，包含程序、Qt 运行时、插件、
  资源和 app-local MSVC 运行库。脚本先校验 exe、Qt 平台插件目录、资源目录
  和 DirectML/CUDA 运行时，再把 `stage\bin` 重命名为应用名，作为 zip 的
  唯一顶层目录。
- 默认和 `-EnableCuda` 都会同时生成两个包。运行包压缩 staging 的运行时目录，
  并在其中写入 `build-info.txt`。符号包只收集 PDB，保持相对目录结构，不包含
  exe、DLL、资源或其他文件。
- PDB 来自安装后的应用、Qt 和插件副本（`windeployqt --pdb`、`LITE_INSTALL_PDB`、
  插件的 `vcpkg_copy_pdbs` 和 onnxruntime 符号）。脚本还会从
  `vcpkg\installed\x64-windows\bin` 按名补齐缺失的 vcpkg 依赖 PDB，并在打包前
  断言应用 PDB 存在、运行包不含 PDB、符号包不含其他文件。
- 排查崩溃时，将符号包解压到运行包目录，或在调试器中把符号包解压后的根目录
  加入符号路径。符号包不能单独运行。
- 产物文件名包含产品版本、flavour 和构建标识，例如
  `DsEditorLite-<version>-win-x64-dml-portable-<sha>.zip` 和
  `DsEditorLite-<version>-win-x64-dml-debug-symbols-<sha>.zip`。工作区有未提交
  改动时构建标识带 `-dirty` 后缀，没有 git 信息时回退为时间戳。每个 zip 旁边
  还会写一个 `.sha256` 文件。
- 建议用 **pwsh**（PowerShell 7）运行；从 git-bash 调 Windows PowerShell 5.1
  会出现 `Get-FileHash is not recognized` 环境问题。
- 便携版是免安装运行，不是数据便携。配置、日志、自动恢复和崩溃 dump 仍写入
  `%APPDATA%\OpenVPI\DS Editor Lite`，并与安装版共用数据目录和单实例锁。
- 产物目录：`dist\portable\`。脚本会输出两个包的路径、大小与 SHA-256。

## CI 便携版产物

`.github/workflows/windows-portable.yml` 只构建 Windows x64 DirectML 便携版，
不构建安装包，也不创建 GitHub Release。

- `push` 到 `main` 或手动触发时构建。PR 只有在改动打包脚本、工作流、CMake 配置、
  依赖清单或 vcpkg overlay 时构建。
- 成功后上传两个 Actions artifact：`windows-x64-dml-portable` 和
  `windows-x64-dml-debug-symbols`，均保留 30 天。产物只使用 Actions artifact
  分发，用户需登录 GitHub 后从最新成功的 `main` 构建下载。
- GitHub 会在 artifact 下载时再包一层 zip，解开后才是便携 zip、符号 zip 及
  各自的 `.sha256` 文件。
- 构建复用现有测试工作流的 Qt 版本、vcpkg 二进制缓存和 ccache 配置，但使用
  独立的 ccache key。

## 产品元数据

产品名称、版本、发布者、版权、URL、可执行文件名、安装器 AppId 和 macOS BundleId
统一在 `cmake\ProductMetadata.cmake` 中维护。CMake 会据此生成应用头文件和打包 JSON；
不要在 C++、PowerShell 或 Inno 模板中重复定义。

安装器 AppId 发布后必须保持稳定，否则 Windows 会将新版本视为另一个应用。

## 签名与当前范围

签名默认关闭。脚本预留 `-SignToolPath`、`-SignCertThumbprint` 和 `-TimestampUrl`。

- 当前不配置自定义应用或安装器图标。
- 当前不注册 `.dspx` 文件关联。
- 当前不构建 CUDA 安装包（默认不打包 cuda；仅在用户主动要求时用 `-EnableCuda`，见下文）。

## CUDA flavor（-EnableCuda，仅按需使用）

**默认不构建 CUDA 安装包**——日常打包一律走上面的 DML 流程。仅当用户明确要求
CUDA 包时，才在任一脚本上追加 `-EnableCuda`：

```powershell
.\packaging\windows\build-installer.ps1 -VcRedistPath "D:\SDK\VC_redist\VC_redist.x64.exe" -EnableCuda
.\packaging\windows\build-portable.ps1 -EnableCuda
```

- `-EnableCuda` 由脚本统一联动，不手动拼 vcpkg/CMake 参数：build-installer.ps1
  的 vcpkg install 会追加 `--x-feature=cuda12`（build-portable.ps1 不跑
  vcpkg，需先用 `update-vcpkg-win.bat cuda12` 把 installed 树同步成 cuda12）；
  configure 追加 `-D LITE_ENABLE_CUDA=ON`；staging 校验断言 staging 内容与
  flavor 一致（多出或缺失 `runtimes/onnx/cuda` 都会报错，带修复指引）。
- 产物命名区分 flavor：`DsEditorLite-<version>-win-x64-cuda-internal.exe`、
  `DsEditorLite-<version>-win-x64-cuda-portable-<sha>.zip` 和
  `DsEditorLite-<version>-win-x64-cuda-debug-symbols-<sha>.zip`。AppId 与
  产品元数据与 DML 包共用，不随 flavor 变化。
- 体积代价：cuda 运行时约 290MB（`onnxruntime_providers_cuda.dll` 一项 275MB）。
- 运行机器需 NVIDIA GPU、支持 CUDA 12 的驱动，以及系统级 CUDA 12 / cuDNN 9
  运行库（ort 的 cuda 资产不自带）。
