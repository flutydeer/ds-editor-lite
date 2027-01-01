[CmdletBinding()]
param(
    [string]$OutputDir = "dist\portable",
    # Build the CUDA flavor: configures LITE_ENABLE_CUDA=ON. Default is the
    # DirectML (DML) flavor. The vcpkg tree must already carry
    # onnxruntime-builds[cuda12] (run vcpkg install with --x-feature=cuda12).
    [switch]$EnableCuda,
    [switch]$NoBuild
)

$ErrorActionPreference = "Stop"

function Invoke-Step {
    param(
        [Parameter(Mandatory = $true)][string]$Title,
        [Parameter(Mandatory = $true)][scriptblock]$Body
    )

    Write-Host ""
    Write-Host "==> $Title" -ForegroundColor Cyan
    & $Body
}

function Invoke-Process {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [Parameter(Mandatory = $true)][string[]]$Arguments,
        [string]$WorkingDirectory = $RepoRoot
    )

    Push-Location $WorkingDirectory
    try {
        & $FilePath @Arguments
        if ($LASTEXITCODE -ne 0) {
            throw "Command failed with exit code $LASTEXITCODE`: $FilePath $($Arguments -join ' ')"
        }
    } finally {
        Pop-Location
    }
}

function Get-ProductMetadata {
    param([Parameter(Mandatory = $true)][string]$DestinationPath)

    $generator = Join-Path $RepoRoot "cmake\GenerateProductMetadata.cmake"
    Invoke-Process "cmake" @(
        "-DOUTPUT_PATH=$DestinationPath",
        "-P",
        $generator
    )
    return Get-Content -LiteralPath $DestinationPath -Raw | ConvertFrom-Json
}

function Get-BuildRevision {
    param([Parameter(Mandatory = $true)][string]$RepositoryRoot)

    $git = Get-Command "git" -ErrorAction SilentlyContinue
    if ($git) {
        $commit = & git -C $RepositoryRoot rev-parse HEAD 2>$null
        if ($LASTEXITCODE -eq 0 -and $commit) {
            $commit = ($commit | Select-Object -First 1).Trim()
            $shortCommit = (& git -C $RepositoryRoot rev-parse --short=7 HEAD 2>$null |
                Select-Object -First 1)
            if ($LASTEXITCODE -eq 0 -and $shortCommit) {
                $shortCommit = $shortCommit.Trim()
            } else {
                $shortCommit = $commit.Substring(0, [Math]::Min(7, $commit.Length))
            }
            $status = & git -C $RepositoryRoot status --porcelain 2>$null
            $dirty = [bool](($status | Out-String).Trim())
            $identifier = $shortCommit
            if ($dirty) {
                $identifier += "-dirty"
            }
            return [pscustomobject]@{
                Id = $identifier
                Commit = $commit
                Dirty = $dirty
            }
        }
    }

    return [pscustomobject]@{
        Id = (Get-Date -Format "yyyyMMdd-HHmmss")
        Commit = "unknown"
        Dirty = $false
    }
}

function Get-ArchiveEntries {
    param([Parameter(Mandatory = $true)][string]$Path)

    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [System.IO.Compression.ZipFile]::OpenRead($Path)
    try {
        return @($archive.Entries | ForEach-Object { $_.FullName -replace '\\', '/' })
    } finally {
        $archive.Dispose()
    }
}

function New-ZipArchive {
    param(
        [Parameter(Mandatory = $true)][string]$SourceDirectory,
        [Parameter(Mandatory = $true)][string]$DestinationPath
    )

    $tempPath = Join-Path (Split-Path -Parent $DestinationPath) (
        ".$(Split-Path -Leaf $DestinationPath).tmp.zip")
    if (Test-Path -LiteralPath $tempPath) {
        Remove-Item -LiteralPath $tempPath -Force
    }
    Compress-Archive -Path $SourceDirectory -DestinationPath $tempPath -CompressionLevel Optimal
    Move-Item -LiteralPath $tempPath -Destination $DestinationPath -Force
}

function Write-Sha256File {
    param([Parameter(Mandatory = $true)][string]$Path)

    $hash = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    $name = [System.IO.Path]::GetFileName($Path)
    Set-Content -LiteralPath "$Path.sha256" -Value "$hash  $name" -Encoding ASCII
    return $hash
}

function Find-VisualStudio {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere -PathType Leaf) {
        $requires = "Microsoft.VisualStudio.Component.VC.Tools.x86.x64"
        $install = & $vswhere -products * -requires $requires -version "[18.0,19.0)" -latest -property installationPath
        if (-not $install) {
            $install = & $vswhere -products * -requires $requires -latest -property installationPath
        }
        if ($install) {
            return $install.Trim()
        }
    }

    $vsRoot = Join-Path $env:ProgramFiles "Microsoft Visual Studio"
    foreach ($major in @("18", "17")) {
        $majorRoot = Join-Path $vsRoot $major
        if (-not (Test-Path -LiteralPath $majorRoot -PathType Container)) {
            continue
        }
        $install = Get-ChildItem -LiteralPath $majorRoot -Directory |
            Where-Object {
                Test-Path -LiteralPath (Join-Path $_.FullName "VC\Auxiliary\Build\vcvarsall.bat")
            } |
            Select-Object -First 1
        if ($install) {
            return $install.FullName
        }
    }

    throw "Visual Studio with the x64 C++ toolchain was not found."
}

function Find-QtDirectory {
    foreach ($candidate in @($env:QT_DIR, $env:Qt6_DIR, $env:QT_ROOT_DIR, $env:CMAKE_PREFIX_PATH)) {
        if ($candidate -and (Test-Path -LiteralPath $candidate -PathType Container)) {
            return (Resolve-Path -LiteralPath $candidate).Path
        }
    }

    $qtRoot = "C:\Qt"
    if (Test-Path -LiteralPath $qtRoot -PathType Container) {
        $candidate = Get-ChildItem -LiteralPath $qtRoot -Directory |
            Sort-Object Name -Descending |
            ForEach-Object { Join-Path $_.FullName "msvc2022_64" } |
            Where-Object { Test-Path -LiteralPath $_ -PathType Container } |
            Select-Object -First 1
        if ($candidate) {
            return (Resolve-Path -LiteralPath $candidate).Path
        }
    }

    throw "Qt was not found. Set QT_DIR or install C:\Qt\<version>\msvc2022_64."
}

function Initialize-BuildEnvironment {
    $vsInstall = Find-VisualStudio
    $vcVars = Join-Path $vsInstall "VC\Auxiliary\Build\vcvarsall.bat"
    $qtDir = Find-QtDirectory

    $environmentCommand = "call `"$vcVars`" x64 >nul && set"
    $environmentLines = & cmd.exe /d /s /c $environmentCommand
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to initialize the Visual Studio x64 developer environment."
    }
    foreach ($line in $environmentLines) {
        $separator = $line.IndexOf("=")
        if ($separator -le 0) {
            continue
        }
        $name = $line.Substring(0, $separator)
        $value = $line.Substring($separator + 1)
        Set-Item -Path "Env:$name" -Value $value
    }

    $env:QT_DIR = $qtDir
    $env:Qt6_DIR = $qtDir
    $env:CMAKE_PREFIX_PATH = $qtDir
    $env:VCPKG_KEEP_ENV_VARS = "QT_DIR;Qt6_DIR;Qt6GuiTools_DIR;CMAKE_PREFIX_PATH"

    Write-Host "Visual Studio: $vsInstall"
    Write-Host "Qt: $qtDir"
}

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RepoRoot = [System.IO.Path]::GetFullPath((Join-Path $ScriptDir "..\.."))
Set-Location $RepoRoot

$ResolvedOutputDir = [System.IO.Path]::GetFullPath((Join-Path $RepoRoot $OutputDir))
New-Item -ItemType Directory -Force -Path $ResolvedOutputDir | Out-Null

$MetadataPath = Join-Path $ResolvedOutputDir "product-metadata.json"
$ProductMetadata = Get-ProductMetadata -DestinationPath $MetadataPath
$ExecutableBaseName = $ProductMetadata.executableBaseName
$ExecutableName = "$ExecutableBaseName.exe"
$BuildRevision = Get-BuildRevision -RepositoryRoot $RepoRoot
$Flavor = if ($EnableCuda) { "cuda" } else { "dml" }
$ArtifactBaseName = "$ExecutableBaseName-$($ProductMetadata.version)-win-x64-$Flavor"
$PortableZipPath = Join-Path $ResolvedOutputDir "$ArtifactBaseName-portable-$($BuildRevision.Id).zip"
$SymbolsZipPath = Join-Path $ResolvedOutputDir "$ArtifactBaseName-debug-symbols-$($BuildRevision.Id).zip"

if (-not $NoBuild) {
    Invoke-Step "Initialize Visual Studio and Qt environment" {
        Initialize-BuildEnvironment
    }

    Invoke-Step "Configure CMake preset package-dml-portable" {
        $configureArgs = @("--preset", "package-dml-portable")
        if ($EnableCuda) {
            # The preset pins LITE_ENABLE_CUDA=OFF for the DML flavor; the
            # switch overrides it so this script and the CMake runtime gate
            # agree on one source of truth.
            $configureArgs += "-DLITE_ENABLE_CUDA=ON"
        }
        Invoke-Process "cmake" $configureArgs
    }

    Invoke-Step "Build package-dml-portable" {
        Invoke-Process "cmake" @("--build", "--preset", "package-dml-portable")
    }
}

$BuildDir = Join-Path $RepoRoot "build\PortableDmlRelease"
if (-not (Test-Path -LiteralPath (Join-Path $BuildDir "out\bin\$ExecutableName"))) {
    throw "Build output not found in $BuildDir (run without -NoBuild first)."
}

$StageDir = Join-Path $ResolvedOutputDir "stage"
$SymbolsStageDir = Join-Path $ResolvedOutputDir "symbols"
$InstalledRuntimeDir = Join-Path $StageDir "bin"
$AppDir = Join-Path $StageDir $ExecutableBaseName
$SymbolsAppDir = Join-Path $SymbolsStageDir $ExecutableBaseName

Invoke-Step "Install to a clean staging tree" {
    if (Test-Path -LiteralPath $StageDir) {
        Remove-Item -LiteralPath $StageDir -Recurse -Force
    }
    if (Test-Path -LiteralPath $SymbolsStageDir) {
        Remove-Item -LiteralPath $SymbolsStageDir -Recurse -Force
    }
    Invoke-Process "cmake" @("--install", $BuildDir, "--prefix", $StageDir)
    if (-not (Test-Path -LiteralPath (Join-Path $InstalledRuntimeDir $ExecutableName))) {
        throw "$ExecutableName not found after install in $InstalledRuntimeDir"
    }

    # The system runtime DLLs are installed at the prefix root, outside the
    # runtime directory. Move them next to the executable so the archive is
    # self-contained on machines without the Visual C++ Redistributable.
    Get-ChildItem -LiteralPath $StageDir -File -Filter "*.dll" | ForEach-Object {
        Move-Item -LiteralPath $_.FullName `
            -Destination (Join-Path $InstalledRuntimeDir $_.Name) -Force
    }

    $packageDir = Join-Path $StageDir $ExecutableBaseName
    if (Test-Path -LiteralPath $packageDir) {
        throw "Unexpected installed directory in staging: $packageDir"
    }
    Rename-Item -LiteralPath $InstalledRuntimeDir -NewName $ExecutableBaseName
}

Invoke-Step "Validate staging layout" {
    $requiredPaths = @(
        (Join-Path $AppDir $ExecutableName),
        (Join-Path $AppDir "plugins"),
        (Join-Path $AppDir "plugins\platforms"),
        (Join-Path $AppDir "Resources"),
        (Join-Path $AppDir "configs"),
        (Join-Path $AppDir "plugins\srt-g2p\G2pPackages")
    )
    foreach ($path in $requiredPaths) {
        if (-not (Test-Path -LiteralPath $path)) {
            throw "Portable staging is missing required path: $path"
        }
    }

    $vcRuntimeDlls = @(Get-ChildItem -LiteralPath $AppDir -File -Filter "vcruntime140*.dll")
    $vcStdDlls = @(Get-ChildItem -LiteralPath $AppDir -File -Filter "msvcp140*.dll")
    if ($vcRuntimeDlls.Count -eq 0 -or $vcStdDlls.Count -eq 0) {
        throw ("Portable staging is missing the app-local MSVC runtime DLLs " +
            "(vcruntime140*.dll and msvcp140*.dll).")
    }

    $cudaRuntimeDir = Join-Path $AppDir "plugins\srt-driver\inferencedrivers\srt-onnxdriver\runtimes\onnx\cuda"
    $dmlRuntimeDir = Join-Path $AppDir "plugins\srt-driver\inferencedrivers\srt-onnxdriver\runtimes\onnx\default"
    $cudaPresent = Test-Path -LiteralPath $cudaRuntimeDir
    if ($EnableCuda -and -not $cudaPresent) {
        throw ("CUDA staging is missing the ONNX Runtime cuda/ runtimes. " +
            "Run vcpkg install with --x-feature=cuda12, then rebuild with -EnableCuda.")
    }
    if (-not $EnableCuda -and $cudaPresent) {
        throw ("DML staging contains the ONNX Runtime cuda/ runtimes (vcpkg tree built " +
            "with --x-feature=cuda12?). " +
            "Rerun vcpkg install without the feature, then rebuild.")
    }
    if (-not $EnableCuda -and -not (Test-Path -LiteralPath $dmlRuntimeDir)) {
        throw "DML staging is missing the ONNX Runtime default runtimes: $dmlRuntimeDir"
    }
}

Invoke-Step "Collect debug symbols into a separate staging tree" {
    New-Item -ItemType Directory -Force -Path $SymbolsAppDir | Out-Null

    $installedPdbs = @(Get-ChildItem -LiteralPath $AppDir -Recurse -File -Filter "*.pdb")
    foreach ($pdb in $installedPdbs) {
        $relativePath = $pdb.FullName.Substring($AppDir.Length) -replace '^[\\/]+', ''
        $destination = Join-Path $SymbolsAppDir $relativePath
        $destinationDir = Split-Path -Parent $destination
        New-Item -ItemType Directory -Force -Path $destinationDir | Out-Null
        Move-Item -LiteralPath $pdb.FullName -Destination $destination -Force
    }

    $remainingPdbs = @(Get-ChildItem -LiteralPath $AppDir -Recurse -File -Filter "*.pdb")
    if ($remainingPdbs.Count -ne 0) {
        throw "Portable runtime staging still contains PDB files after symbol collection."
    }

    # vcpkg's app-local deployment copies runtime DLLs but not every PDB. Resolve
    # the missing dependency symbols by name from the vcpkg release bin tree.
    $vcpkgBin = Join-Path $RepoRoot "vcpkg\installed\x64-windows\bin"
    if (-not (Test-Path -LiteralPath $vcpkgBin -PathType Container)) {
        throw "vcpkg release bin not found: $vcpkgBin"
    }
    $copied = 0
    Get-ChildItem -LiteralPath $AppDir -Recurse -File -Filter "*.dll" | ForEach-Object {
        $relativeDir = $_.DirectoryName.Substring($AppDir.Length) -replace '^[\\/]+', ''
        $pdbName = [System.IO.Path]::GetFileNameWithoutExtension($_.Name) + ".pdb"
        $destinationDir = if ($relativeDir) {
            Join-Path $SymbolsAppDir $relativeDir
        } else {
            $SymbolsAppDir
        }
        $destination = Join-Path $destinationDir $pdbName
        $source = Join-Path $vcpkgBin $pdbName
        if ((Test-Path -LiteralPath $source -PathType Leaf) -and
            -not (Test-Path -LiteralPath $destination -PathType Leaf)) {
            New-Item -ItemType Directory -Force -Path $destinationDir | Out-Null
            Copy-Item -LiteralPath $source -Destination $destination
            $copied++
        }
    }
    Write-Host "Collected $copied vcpkg dependency PDB(s)."

    $symbolFiles = @(Get-ChildItem -LiteralPath $SymbolsAppDir -Recurse -File -Filter "*.pdb")
    if ($symbolFiles.Count -eq 0) {
        throw "No PDB symbols were collected for the portable package."
    }
    $applicationPdb = Join-Path $SymbolsAppDir "$ExecutableBaseName.pdb"
    if (-not (Test-Path -LiteralPath $applicationPdb -PathType Leaf)) {
        throw "Application PDB is missing from symbol staging: $applicationPdb"
    }
    $unexpectedFiles = @(Get-ChildItem -LiteralPath $SymbolsAppDir -Recurse -File |
        Where-Object { $_.Extension -ine ".pdb" })
    if ($unexpectedFiles.Count -ne 0) {
        throw "Symbol staging contains non-PDB files."
    }
}

Invoke-Step "Write build information" {
    $dirtyLabel = if ($BuildRevision.Dirty) { "yes" } else { "no" }
    $buildInfoLines = @(
        "Product: $($ProductMetadata.productName)",
        "Version: $($ProductMetadata.version)",
        "Revision: $($BuildRevision.Commit)",
        "WorkingTreeDirty: $dirtyLabel",
        "Platform: Windows x64",
        "Flavor: $Flavor",
        "BuiltUtc: $((Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ'))"
    )
    Set-Content -LiteralPath (Join-Path $AppDir "build-info.txt") -Value $buildInfoLines -Encoding ASCII
}

Invoke-Step "Package portable zip" {
    New-ZipArchive -SourceDirectory $AppDir -DestinationPath $PortableZipPath
}

Invoke-Step "Package debug symbols zip" {
    New-ZipArchive -SourceDirectory $SymbolsAppDir -DestinationPath $SymbolsZipPath
}

Invoke-Step "Validate archives" {
    $prefix = "$ExecutableBaseName/"
    $portableEntries = @(Get-ArchiveEntries -Path $PortableZipPath)
    if ($portableEntries.Count -eq 0) {
        throw "Portable archive is empty: $PortableZipPath"
    }
    $outsidePortableRoot = @($portableEntries | Where-Object {
        -not $_.StartsWith($prefix, [System.StringComparison]::Ordinal)
    })
    if ($outsidePortableRoot.Count -ne 0) {
        throw "Portable archive must contain a single top-level directory: $prefix"
    }
    $portablePdbs = @($portableEntries | Where-Object {
        $_.EndsWith(".pdb", [System.StringComparison]::OrdinalIgnoreCase)
    })
    if ($portablePdbs.Count -ne 0) {
        throw "Portable archive contains PDB files: $($portablePdbs -join ', ')"
    }
    if ($portableEntries -notcontains "$prefix$ExecutableName") {
        throw "Portable archive does not contain $ExecutableName at its root."
    }

    $symbolEntries = @(Get-ArchiveEntries -Path $SymbolsZipPath)
    if ($symbolEntries.Count -eq 0) {
        throw "Debug symbol archive is empty: $SymbolsZipPath"
    }
    $outsideSymbolRoot = @($symbolEntries | Where-Object {
        -not $_.StartsWith($prefix, [System.StringComparison]::Ordinal)
    })
    if ($outsideSymbolRoot.Count -ne 0) {
        throw "Debug symbol archive must contain a single top-level directory: $prefix"
    }
    $symbolFiles = @($symbolEntries | Where-Object { -not $_.EndsWith("/") })
    if ($symbolFiles.Count -eq 0) {
        throw "Debug symbol archive does not contain any files."
    }
    $nonPdbEntries = @($symbolFiles | Where-Object {
        -not $_.EndsWith(".pdb", [System.StringComparison]::OrdinalIgnoreCase)
    })
    if ($nonPdbEntries.Count -ne 0) {
        throw "Debug symbol archive contains non-PDB files: $($nonPdbEntries -join ', ')"
    }
    if ($symbolFiles -notcontains "$prefix$ExecutableBaseName.pdb") {
        throw "Debug symbol archive does not contain the application PDB."
    }
}

$PortableHash = Write-Sha256File -Path $PortableZipPath
$SymbolsHash = Write-Sha256File -Path $SymbolsZipPath
$PortableSizeMB = [math]::Round((Get-Item -LiteralPath $PortableZipPath).Length / 1MB, 1)
$SymbolsSizeMB = [math]::Round((Get-Item -LiteralPath $SymbolsZipPath).Length / 1MB, 1)

Write-Host ""
Write-Host "Portable zip created: $PortableZipPath" -ForegroundColor Green
Write-Host "Size: $PortableSizeMB MB"
Write-Host "SHA-256: $PortableHash"
Write-Host ""
Write-Host "Debug symbols zip created: $SymbolsZipPath" -ForegroundColor Green
Write-Host "Size: $SymbolsSizeMB MB"
Write-Host "SHA-256: $SymbolsHash"
