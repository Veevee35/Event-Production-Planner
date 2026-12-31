param(
    [string] $UnrealRoot = 'D:\UE_5.9',
    [string] $Map = '/Game/TSAV/App/L_TSAV_App',
    [switch] $Build,
    [switch] $ValidateOnly
)
$ErrorActionPreference = 'Stop'
$TsavRoot = Split-Path -Parent $PSScriptRoot
$TsavProject = Join-Path $TsavRoot 'LiveEventTest.uproject'
$EngineVersion = Get-Content -LiteralPath "$UnrealRoot\Engine\Build\Build.version" -Raw | ConvertFrom-Json
if ($EngineVersion.MajorVersion -ne 5 -or $EngineVersion.MinorVersion -ne 9) {
    throw 'The primary project requires UE 5.9. Use Start-TSAVSuperStage.ps1 for the separate UE 5.8 editor.'
}
if (!$ValidateOnly -or $Build) { & (Join-Path $PSScriptRoot 'Restore-FixtureModels.ps1') }
if ($Build) {
    & (Join-Path $UnrealRoot 'Engine\Build\BatchFiles\Build.bat') LiveEventTestEditor Win64 Development "-Project=$TsavProject" -WaitMutex -NoHotReloadFromIDE
    if ($LASTEXITCODE -ne 0) { throw "TSAV editor build failed ($LASTEXITCODE)." }
}
& python -B "$PSScriptRoot\QA\native_editor.py" --engine $UnrealRoot
if ($LASTEXITCODE -ne 0) { throw 'Editor preflight failed. Refresh the UE 5.9 editor with Start-TSAVPreVis.ps1 -Build.' }
if ($ValidateOnly) { return }
$TsavEditor = Join-Path $UnrealRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
if (-not (Test-Path -LiteralPath $TsavEditor)) { throw "UnrealEditor.exe not found: $TsavEditor" }
$TsavLaunchArgs = @(('"' + $TsavProject + '"'), ('"' + $Map + '"'), '-DisablePlugins=SuperStage')
$TsavProcess = Start-Process -FilePath $TsavEditor -ArgumentList $TsavLaunchArgs -WorkingDirectory $TsavRoot -WindowStyle Hidden -PassThru
Write-Host "Event Production Planner launched at $Map with SuperStage disabled (PID $($TsavProcess.Id)). Open Tools > Lighting Console."
