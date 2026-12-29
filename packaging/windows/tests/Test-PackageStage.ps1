param([string]$CMake = 'cmake')

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot '..\PackageStage.ps1')

function Assert-Failure {
    param([scriptblock]$Action, [string]$Pattern)
    try {
        & $Action
    } catch {
        if ($_.Exception.Message -notmatch $Pattern) { throw }
        return
    }
    throw "Expected an error matching $Pattern"
}

function Test-DeploymentFailure {
    param([string]$Directory, [int]$ExitCode, [string]$Pattern)
    $module = (Resolve-Path -LiteralPath "$PSScriptRoot\..\..\..\cmake\DeployQtWindows.cmake").Path
    $script = Join-Path $Directory 'install.cmake'
    [System.IO.File]::WriteAllText($script, @'
include("${DEPLOY_MODULE}")
lite_deploy_windows_qt("${CMAKE_CURRENT_LIST_DIR}/deploy.cmd" "${CMAKE_CURRENT_LIST_DIR}/application.exe" "." "." Release)
file(TOUCH "${CMAKE_CURRENT_LIST_DIR}/published")
'@)
    [System.IO.File]::WriteAllText((Join-Path $Directory 'deploy.cmd'), "@exit /b $ExitCode")
    foreach ($file in @('application.exe', 'Qt6Core.dll', 'Qt6Qml.dll', 'Qt6Quick.dll')) {
        [System.IO.File]::WriteAllText((Join-Path $Directory $file), 'stub')
    }
    $ErrorActionPreference = 'Continue'
    $log = & $CMake "-DDEPLOY_MODULE:FILEPATH=$module" -P $script 2>&1 | Out-String
    $code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($code -eq 0 -or $log -notmatch $Pattern -or
        (Test-Path -LiteralPath (Join-Path $Directory 'published'))) {
        throw "Deployment did not stop as expected ($Pattern). $log"
    }
}

$root = New-PackageStage ([System.IO.Path]::GetTempPath())
try {
    $parent = Join-Path $root.Path 'stage files'
    $sibling = [System.IO.Directory]::CreateDirectory((Join-Path $parent 'dml')).FullName
    $sentinel = Join-Path $sibling 'keep.txt'
    [System.IO.File]::WriteAllText($sentinel, 'original')
    $first = New-PackageStage $parent
    $second = New-PackageStage $parent
    Remove-PackageStage $first
    if ((Test-Path -LiteralPath $first.Path) -or -not (Test-Path -LiteralPath $second.Path)) {
        throw 'Staging directories are not isolated'
    }
    $marker = Join-Path $second.Path '.dsel-owner'
    [System.IO.File]::WriteAllText($marker, 'changed')
    Assert-Failure { Remove-PackageStage $second } 'ownership marker'
    [System.IO.File]::WriteAllText($marker, $second.Token)
    $link = Join-Path $second.Path 'linked'
    New-Item -ItemType Junction -Path $link -Target $sibling | Out-Null
    try {
        Assert-Failure { New-PackageStage (Join-Path $link 'nested') } 'junction'
        Assert-Failure { Remove-PackageStage $second } 'link in staging'
    } finally {
        [System.IO.Directory]::Delete($link)
    }
    Remove-PackageStage $second
    Assert-Failure { Invoke-PackageStage $parent { throw 'interrupted' } } 'interrupted'
    if (Get-ChildItem -LiteralPath $parent -Force -Filter 'dsel-*') {
        throw 'An interrupted build left staging files behind'
    }
    $source = Join-Path $root.Path 'keep.txt'
    [System.IO.File]::WriteAllText($source, 'complete')
    # The system exception for an existing destination is localized.
    Assert-Failure { Publish-PackageFile $source $sibling } '.+'
    if ([System.IO.File]::ReadAllText($sentinel) -cne 'original' -or
        (Get-ChildItem -LiteralPath $sibling -Filter '*.partial' -Force)) {
        throw 'Publishing overwrote existing data or left an unfinished file'
    }
    $result = Publish-PackageFile $source $parent
    if ([System.IO.File]::ReadAllText($result) -cne 'complete') {
        throw 'Publishing did not preserve the package contents'
    }
    Test-DeploymentFailure $parent 9 'return code\D*9'
    Test-DeploymentFailure $parent 0 'qwindows\.dll'
    $platforms = [System.IO.Directory]::CreateDirectory((Join-Path $parent 'plugins\platforms'))
    [System.IO.File]::WriteAllText((Join-Path $platforms.FullName 'qwindows.dll'), 'stub')
    $basic = [System.IO.Directory]::CreateDirectory((Join-Path $parent 'qml\QtQuick\Controls\Basic'))
    [System.IO.File]::WriteAllText((Join-Path $basic.FullName 'qmldir'), 'plugin basicplugin')
    Test-DeploymentFailure $parent 0 'basicplugin\.dll'
    Write-Host 'Staging, publication and deployment failure checks passed.'
} finally {
    Remove-PackageStage $root
}

# The last native invocation intentionally failed during the incomplete deployment test.
exit 0
