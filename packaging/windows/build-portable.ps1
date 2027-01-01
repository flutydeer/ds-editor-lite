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
    foreach ($candidate in @($env:QT_DIR, $env:Qt6_DIR, $env:CMAKE_PREFIX_PATH)) {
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

. (Join-Path $ScriptDir "PackageStage.ps1")
$ResolvedOutputDir = Resolve-RepoPath $OutputDir
$BuildDir = Join-Path $RepoRoot "build\PortableDmlRelease"

Invoke-Step "Initialize Visual Studio and Qt environment" {
    Initialize-BuildEnvironment
}

if (-not $NoBuild) {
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

Invoke-PackageStage -Parent (Join-Path $RepoRoot "dist\stage\portable") -Body {
    param($WorkDir)
    $ProductMetadata = Get-ProductMetadata -DestinationPath (Join-Path $WorkDir "product-metadata.json")
    $ExecutableName = "$($ProductMetadata.executableBaseName).exe"
    $StageDir = Join-Path $WorkDir "install"
    $AppDir = Join-Path $StageDir "bin"
    Invoke-Step "Install to a clean staging tree" {
        Invoke-Process "cmake" @("--install", $BuildDir, "--prefix", $StageDir)
        Assert-PackageLayout -AppDir $AppDir -Metadata $ProductMetadata -EnableCuda:$EnableCuda
    }

    # windeployqt (--pdb) and LITE_INSTALL_PDB already installed the Qt and app
    # PDBs. vcpkg ships each dependency's PDB next to its DLL but its applocal
    # deploy copies only the DLLs, so for every installed DLL pull the same-named
    # PDB from the vcpkg release bin. Kept here (packaging), not in CMake, so the
    # build system stays vcpkg-agnostic.
    Invoke-Step "Copy vcpkg dependency PDBs" {
        $vcpkgBin = Join-Path $RepoRoot "vcpkg\installed\x64-windows\bin"
        if (-not (Test-Path -LiteralPath $vcpkgBin -PathType Container)) {
            throw "vcpkg release bin not found: $vcpkgBin"
        }
        $copied = 0
        Get-ChildItem -LiteralPath $AppDir -Recurse -Filter "*.dll" | ForEach-Object {
            $pdbName = [System.IO.Path]::GetFileNameWithoutExtension($_.Name) + ".pdb"
            $src = Join-Path $vcpkgBin $pdbName
            $dst = Join-Path $_.DirectoryName $pdbName
            if ((Test-Path -LiteralPath $src -PathType Leaf) -and
                -not (Test-Path -LiteralPath $dst -PathType Leaf)) {
                Copy-Item -LiteralPath $src -Destination $dst
                $copied++
            }
        }
        Write-Host "Copied $copied vcpkg dependency PDB(s)."
    }

    $PdbCount = (Get-ChildItem -LiteralPath $AppDir -Recurse -Filter "*.pdb").Count
    if ($PdbCount -eq 0) {
        throw "No PDB symbols in the installed tree - build was not RelWithDebInfo?"
    }

    $Timestamp = Get-Date -Format "yyyyMMdd-HHmm"
    $flavor = if ($EnableCuda) { "cuda" } else { "dml" }
    $ZipName = "$($ProductMetadata.executableBaseName)-$Timestamp-win-x64-$flavor-portable.zip"
    $archive = Join-Path $WorkDir $ZipName
    Invoke-Step "Package portable zip" {
        Compress-Archive -Path (Join-Path $AppDir "*") -DestinationPath $archive -CompressionLevel Optimal
    }
    $ZipPath = Publish-PackageFile -Source $archive -OutputDirectory $ResolvedOutputDir
    $ZipSize = (Get-Item -LiteralPath $ZipPath).Length
    $ZipHash = (Get-FileHash -LiteralPath $ZipPath -Algorithm SHA256).Hash
    Write-Host ""
    Write-Host "Portable zip created: $ZipPath" -ForegroundColor Green
    Write-Host "Size: $([math]::Round($ZipSize / 1MB, 1)) MB"
    Write-Host "SHA-256: $ZipHash"
}
