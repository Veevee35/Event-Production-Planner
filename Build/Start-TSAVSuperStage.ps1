param(
    [string] $UnrealRoot = 'C:\UE_5.8',
    [switch] $Build,
    [switch] $ValidateOnly
)
$ErrorActionPreference = 'Stop'
$TsavRoot = Join-Path (Split-Path -Parent $PSScriptRoot) 'Saved\SuperStage58'
$TsavProject = Join-Path $TsavRoot 'LiveEventTest.uproject'
$EngineVersion = Get-Content -LiteralPath "$UnrealRoot\Engine\Build\Build.version" -Raw | ConvertFrom-Json
if ($EngineVersion.MajorVersion -ne 5 -or $EngineVersion.MinorVersion -ne 8) {
    throw 'The SuperStage workspace requires a matching UE 5.8 engine and vendor plugin.'
}
$TsavStatus = & (Join-Path $PSScriptRoot 'Test-SuperStage.ps1') -UnrealRoot $UnrealRoot -AsObject
if ($Build) {
    & python -B "$PSScriptRoot\QA\editor_workspace.py"
    if ($LASTEXITCODE -ne 0) { throw 'Unable to prepare the isolated SuperStage workspace.' }
    & (Join-Path $PSScriptRoot 'Restore-FixtureModels.ps1') -Destination "$TsavRoot\Build\ShowFixtures\Models.bin"
    # The vendor plugin is enabled only after UBT has compiled the native modules.
    & (Join-Path $UnrealRoot 'Engine\Build\BatchFiles\Build.bat') LiveEventTestEditor Win64 Development "-Project=$TsavProject" -WaitMutex -NoHotReloadFromIDE -NoUBA -NoUBALocal -DisableAdaptiveUnity
    if ($LASTEXITCODE -ne 0) { throw "TSAV editor build failed ($LASTEXITCODE)." }
}
& python -B "$PSScriptRoot\QA\native_editor.py" --engine $UnrealRoot --superstage
if ($LASTEXITCODE -ne 0) { throw 'SuperStage preflight failed. Build the isolated editor with Start-TSAVSuperStage.ps1 -Build.' }
if ($ValidateOnly) { $TsavStatus | Format-List; return }
$TsavEditor = Join-Path $UnrealRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
if (-not (Test-Path -LiteralPath $TsavEditor)) { throw "UnrealEditor.exe not found: $TsavEditor" }
if (-not (Test-Path -LiteralPath (Join-Path $TsavRoot 'Binaries\Win64\UnrealEditor-LiveEventTest.dll'))) {
    throw 'Build the TSAV editor first: run this script with -Build.'
}
# SuperShader must load at PostConfigInit, before project modules and materials.
# Enable at process startup; loading it from an already-open editor is too late.
$TsavLaunchArgs = @(('"' + $TsavProject + '"'), '/Engine/Maps/Entry', '-EnablePlugins=SuperStage')
$TsavProcess = Start-Process -FilePath $TsavEditor -ArgumentList $TsavLaunchArgs -WorkingDirectory $TsavRoot -WindowStyle Hidden -PassThru
Write-Host "Event Production Planner + SuperStage $($TsavStatus.Version) launched (PID $($TsavProcess.Id)). Open Tools > SuperStage or the SuperStage toolbar."
