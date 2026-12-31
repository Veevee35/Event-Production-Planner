# Build, test and package one Windows release. Does not publish or replace a release.
[CmdletBinding()]
param(
    [string]$UnrealRoot = 'D:\UE_5.9',
    [string]$Python = 'python',
    [string[]]$PreviousInstaller = @(),
    [string]$OutputDirectory,
    [switch]$CheckOnly
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$version = (Get-Content -Raw -LiteralPath "$PSScriptRoot\Installer\version.txt").Trim()
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw "Invalid Windows Installer version $version" }
if (!(Select-String -Quiet -LiteralPath "$repo\Config\DefaultGame.ini" -Pattern ('^ProjectVersion=' + [Regex]::Escape($version) + '$'))) {
    throw 'Set ProjectVersion and Build/Installer/version.txt to the same release number.'
}
if (!$OutputDirectory) { $OutputDirectory = Join-Path $repo 'Saved\WindowsRelease' }
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
$dev = Join-Path $repo 'Saved\Packages\TSAV59Live'
$shipping = Join-Path $OutputDirectory "Shipping-$version"
$release = Join-Path $OutputDirectory "Release\$version"
$msi = Join-Path $release "Event-Production-Planner-$version-Win64.msi"
$identity = Join-Path $OutputDirectory "Source-$version.json"
$tests = Join-Path $OutputDirectory "Checks-$version"
function Invoke-ReleasePython {
    & $Python -B @args
    if ($LASTEXITCODE) { throw "Release check failed ($LASTEXITCODE) in $($args[0])." }
}
$oldWork = $env:TSAV_RELEASE_WORK
$oldEngine = $env:UE_ROOT
try {
    $env:TSAV_RELEASE_WORK = $OutputDirectory
    $env:UE_ROOT = $UnrealRoot
    & $Python -B -c "import msilib, sys; assert msilib.AMD64 and sys.version_info >= (3, 10)"
    if ($LASTEXITCODE) { throw 'Use 64-bit Python 3.10 with msilib.' }
    foreach ($previous in $PreviousInstaller) {
        if (!(Test-Path -LiteralPath $previous -PathType Leaf)) { throw "Missing previous MSI $previous" }
    }
    & "$PSScriptRoot\Restore-FixtureModels.ps1"
    if ($CheckOnly) {
        Write-Host "Release inputs OK for $version"
        return
    }
    if (!$PreviousInstaller.Count) { throw 'Supply at least one previous MSI for the upgrade checks.' }
    foreach ($existing in $shipping, $release, "$OutputDirectory\Stage\$version", $tests, $identity) {
        if (Test-Path -LiteralPath $existing) { throw "Existing build at $existing. Use a new OutputDirectory or a new version." }
    }
    Invoke-ReleasePython "$PSScriptRoot\QA\provenance.py" $identity --create
    Invoke-ReleasePython "$PSScriptRoot\QA\run.py" planner server standby docs browser restore field mobile load --tls --rounds 60 --evidence $tests
    & "$PSScriptRoot\Package-TSAVPreVis.ps1" -Configuration Development -UnrealRoot $UnrealRoot -ArchiveDirectory $dev
    Invoke-ReleasePython "$PSScriptRoot\QA\provenance.py" $identity --dev $dev
    Invoke-ReleasePython "$PSScriptRoot\QA\run.py" native recovery bridge --archive $dev --render --publish-samples --evidence $tests
    & "$PSScriptRoot\Package-TSAVPreVis.ps1" -Configuration Shipping -UnrealRoot $UnrealRoot -ArchiveDirectory $shipping
    $gallery = New-Item -ItemType Directory -Force -Path "$shipping\Windows\FixtureReview"
    Get-ChildItem -LiteralPath "$dev\Windows\FixtureReview" -File |
        Where-Object { $_.Name -match '^(Fixtures-\d+\.png|Fixtures\.(html|csv)|Parts\.csv)$' } |
        Copy-Item -Destination $gallery.FullName -Force
    Invoke-ReleasePython "$PSScriptRoot\QA\provenance.py" $identity --dev $dev --shipping $shipping
    & $Python -B "$PSScriptRoot\Installer\stage.py" --project $repo --windows "$shipping\Windows" --engine "$UnrealRoot\Engine"
    if ($LASTEXITCODE) { throw 'Shipping preflight failed.' }
    & $Python -B "$PSScriptRoot\Installer\package.py"
    if ($LASTEXITCODE) { throw 'MSI creation failed.' }
    & $Python -B "$PSScriptRoot\Installer\verify.py" $msi @PreviousInstaller
    if ($LASTEXITCODE) { throw 'MSI verification failed.' }
    Invoke-ReleasePython "$PSScriptRoot\QA\run.py" helpers installer --release-root $OutputDirectory --previous $PreviousInstaller[0] --evidence $tests
    Invoke-ReleasePython "$PSScriptRoot\QA\provenance.py" $identity --dev $dev --shipping $shipping
    Write-Host "Verified $msi and $msi.sha256"
} finally {
    $env:TSAV_RELEASE_WORK = $oldWork
    $env:UE_ROOT = $oldEngine
}
