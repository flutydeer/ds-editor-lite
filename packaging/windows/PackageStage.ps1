# Packaging only owns fresh children of a staging parent. A configured directory is never disposable.
function Resolve-RepoPath {
    param([Parameter(Mandatory)][string]$Path)

    if ([System.IO.Path]::IsPathRooted($Path)) {
        return [System.IO.Path]::GetFullPath($Path)
    }
    return [System.IO.Path]::GetFullPath((Join-Path $RepoRoot $Path))
}

function Assert-PlainPackagePath {
    param([Parameter(Mandatory)][string]$Path)

    $current = [System.IO.DirectoryInfo]::new([System.IO.Path]::GetFullPath($Path))
    while ($null -ne $current) {
        if (($current.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -and
            $current.Attributes -ne -1) {
            throw "A packaging path crosses a junction or symbolic link: $($current.FullName)"
        }
        $current = $current.Parent
    }
}

function New-PackageStage {
    param([Parameter(Mandatory)][string]$Parent)

    $root = [System.IO.Path]::GetFullPath($Parent)
    Assert-PlainPackagePath $root
    $root = [System.IO.Directory]::CreateDirectory($root).FullName
    Assert-PlainPackagePath $root
    $token = [guid]::NewGuid().ToString('N')
    $stage = Join-Path $root "dsel-$token"
    # Never adopt a previous run, even after an interruption.
    New-Item -ItemType Directory -Path $stage -ErrorAction Stop | Out-Null
    Assert-PlainPackagePath $stage
    $marker = Join-Path $stage '.dsel-owner'
    $file = [System.IO.File]::Open($marker, [System.IO.FileMode]::CreateNew)
    try {
        $bytes = [System.Text.Encoding]::ASCII.GetBytes($token)
        $file.Write($bytes, 0, $bytes.Length)
    } finally {
        $file.Dispose()
    }
    return [pscustomobject]@{ Parent = $root; Path = $stage; Token = $token }
}

function Remove-PackageStage {
    param([Parameter(Mandatory)]$Stage)

    $path = [System.IO.Path]::GetFullPath($Stage.Path)
    $parent = [System.IO.Path]::GetFullPath($Stage.Parent)
    $expected = Join-Path $parent "dsel-$($Stage.Token)"
    if ($Stage.Token -cnotmatch '^[0-9a-f]{32}$' -or $path -cne $expected) {
        throw "Refusing to clean an unrecognized staging directory: $path"
    }
    Assert-PlainPackagePath $path
    $marker = Join-Path $path '.dsel-owner'
    if (-not [System.IO.File]::Exists($marker) -or
        ([System.IO.File]::GetAttributes($marker) -band [System.IO.FileAttributes]::ReparsePoint) -or
        [System.IO.File]::ReadAllText($marker) -cne $Stage.Token) {
        throw "The staging ownership marker is missing or has changed: $path"
    }

    # Windows PowerShell and PowerShell Core differ in how they recurse into directory links.
    $pending = [System.Collections.Generic.Stack[System.IO.DirectoryInfo]]::new()
    $pending.Push([System.IO.DirectoryInfo]::new($path))
    while ($pending.Count) {
        $directory = $pending.Pop()
        foreach ($entry in $directory.EnumerateFileSystemInfos()) {
            if ($entry.Attributes -band [System.IO.FileAttributes]::ReparsePoint) {
                throw "Refusing to follow a link in staging: $($entry.FullName)"
            }
            if ($entry -is [System.IO.DirectoryInfo]) {
                $pending.Push($entry)
            }
        }
    }
    Remove-Item -LiteralPath $path -Recurse -Force -ErrorAction Stop
}

function Publish-PackageFile {
    param(
        [Parameter(Mandatory)][string]$Source,
        [Parameter(Mandatory)][string]$OutputDirectory
    )

    $root = [System.IO.Path]::GetFullPath($OutputDirectory)
    Assert-PlainPackagePath $root
    [System.IO.Directory]::CreateDirectory($root) | Out-Null
    $target = Join-Path $root ([System.IO.Path]::GetFileName($Source))
    $partial = Join-Path $root ('.dsel-' + [guid]::NewGuid().ToString('N') + '.partial')
    $stream = [System.IO.File]::Open($partial, [System.IO.FileMode]::CreateNew)
    try {
        try {
            $inputFile = [System.IO.File]::OpenRead($Source)
            try {
                if ($inputFile.Length -eq 0) { throw "Empty package: $Source" }
                $inputFile.CopyTo($stream)
            } finally {
                $inputFile.Dispose()
            }
        } finally {
            $stream.Dispose()
        }
        # The final rename is on the output volume and refuses concurrent name collisions.
        [System.IO.File]::Move($partial, $target)
        return $target
    } finally {
        if ([System.IO.File]::Exists($partial)) {
            [System.IO.File]::Delete($partial)
        }
    }
}

function Invoke-PackageStage {
    param(
        [Parameter(Mandatory)][string]$Parent,
        [Parameter(Mandatory)][scriptblock]$Body
    )

    $stage = New-PackageStage -Parent $Parent
    try {
        & $Body $stage.Path
    } finally {
        Remove-PackageStage -Stage $stage
    }
}

function Assert-PackageLayout {
    param(
        [Parameter(Mandatory)][string]$AppDir,
        [Parameter(Mandatory)]$Metadata,
        [switch]$EnableCuda
    )

    $configRoot = (Resolve-Path -LiteralPath "$PSScriptRoot\..\..\src\app\Modules\FillLyric\configs").Path
    $configs = Get-ChildItem -LiteralPath $configRoot -File -Recurse | ForEach-Object {
        "configs" + $_.FullName.Substring($configRoot.Length)
    }
    $requiredFiles = @(
        "$($Metadata.executableBaseName).exe",
        "$($Metadata.connectorExecutableBaseName).exe",
        "plugins\platforms\qwindows.dll",
        "qml\QtQuick\Controls\qmldir",
        "plugins\srt-driver\inferencedrivers\srt-onnxdriver\srt-onnxdriver.dll",
        "plugins\srt-driver\inferencedrivers\srt-onnxdriver\runtimes\onnx\default\onnxruntime.dll"
    ) + $configs
    foreach ($relative in $requiredFiles) {
        $file = [System.IO.FileInfo]::new((Join-Path $AppDir $relative))
        if (-not $file.Exists -or $file.Length -eq 0) {
            throw "Missing or empty file in the package: $relative"
        }
    }
    foreach ($relative in @("Resources", "plugins\srt-g2p\G2pPackages")) {
        $directory = Join-Path $AppDir $relative
        if (-not [System.IO.Directory]::Exists($directory) -or
            -not (Get-ChildItem -LiteralPath $directory -Force | Select-Object -First 1)) {
            throw "Missing or empty directory in the package: $relative"
        }
    }
    $cuda = Join-Path $AppDir "plugins\srt-driver\inferencedrivers\srt-onnxdriver\runtimes\onnx\cuda"
    if ([System.IO.Directory]::Exists($cuda) -ne [bool]$EnableCuda) {
        throw "The installed ONNX runtime does not match the selected flavor. Check vcpkg features and rebuild."
    }
}
