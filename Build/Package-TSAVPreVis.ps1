param(
    [ValidateSet('Development', 'Shipping')]
    [string] $Configuration = 'Shipping',

    [string] $UnrealRoot = 'D:\UE_5.9',

    [string] $ArchiveDirectory
)

$ErrorActionPreference = 'Stop'

$TsavProjectRoot = Split-Path -Parent $PSScriptRoot
$TsavProjectFile = Join-Path $TsavProjectRoot 'LiveEventTest.uproject'
$TsavRunUat = Join-Path $UnrealRoot 'Engine\Build\BatchFiles\RunUAT.bat'

if (-not $ArchiveDirectory) {
    $Folder = if ($Configuration -eq 'Development') { 'TSAV59Live' } else { "TSAV59$Configuration" }
    $ArchiveDirectory = Join-Path $TsavProjectRoot "Saved\Packages\$Folder"
}

if (-not (Test-Path -LiteralPath $TsavRunUat)) {
    throw "RunUAT.bat was not found under UnrealRoot: $UnrealRoot"
}

# These plugins belong to the editor/Codex authoring target. Unreal's cooker is
# hosted by UnrealEditor, so explicitly disabling them prevents editor receipts
# from expanding a standalone cook. Runtime dependencies (DMX, NDI, media I/O,
# Enhanced Input, and procedural meshes) remain enabled through the game receipt.
$TsavEditorOnlyPlugins = @(
    # The supplied SuperStage distribution has editor DLLs only, with no Source
    # or non-editor link libraries. Load it through Start-TSAVSuperStage.ps1.
    'SuperStage',
    'TSAVPrevisTools',
    'OpenXR',
    'VirtualScouting',
    'HDRIBackdrop',
    'SunPosition',
    'VirtualProductionUtilities',
    'LiveLink',
    'Composite',
    'RemoteControl',
    'nDisplay',
    'AjaMedia',
    'BlackmagicMedia',
    'AppleProResMedia',
    'HAPMedia',
    'PixelStreaming',
    'MovieRenderPipeline',
    'DatasmithCADImporter',
    'DatasmithImporter',
    'DatasmithInterchange',
    'DatasmithMVR',
    'DatasmithFBXImporter',
    'DatasmithRuntime',
    'DaySequence',
    'DMXControlConsole',
    'DMXDisplayCluster',
    # DMXFixtures remains enabled: the generated catalog deliberately uses its
    # runtime base/yoke/head/lens meshes when a GDTF omits authored geometry.
    'DMXPixelMapping',
    'LiveLinkControlRig',
    'LiveLinkHub',
    'LiveLinkOverNDisplay',
    'LiveLinkCamera',
    'MetaHuman',
    'MetaHumanCalibrationProcessing',
    'MetaHumanCoreTech',
    'MetaHumanLiveLink',
    'MetaHumanCharacter',
    'MetaHumanCalibrationDiagnostics',
    'MetasoundExperimental',
    'MIDIDevice',
    'PanoramicCapture',
    'RemoteControlProtocolDMX',
    'RemoteControlProtocolMIDI',
    'RemoteControlProtocolOSC',
    'RemoteControlWebInterface',
    'RemoteDatabaseSupport',
    'WinDualShock',
    'ModelContextProtocol',
    'MCPClientToolset',
    'AllToolsets'
)

$TsavCookerOptions = '-CustomConfig=TSAVDX12 -SkipZenStore -EnablePlugins=Cascade -DisablePlugins=' + ($TsavEditorOnlyPlugins -join ',')
$TsavUatArguments = @(
    'BuildCookRun',
    "-project=$TsavProjectFile",
    '-noP4',
    '-platform=Win64',
    "-clientconfig=$Configuration",
    '-build',
    '-cook',
    '-stage',
    '-nodebuginfo',
    '-pak',
    '-iostore',
    '-archive',
    "-archivedirectory=$ArchiveDirectory",
    '-map=/Game/TSAV/App/L_TSAV_App',
    "-AdditionalCookerOptions=$TsavCookerOptions",
    '-utf8output'
)

& $TsavRunUat @TsavUatArguments
if ($LASTEXITCODE -ne 0) {
    throw "Event Production Planner packaging failed with exit code $LASTEXITCODE."
}

& (Join-Path $PSScriptRoot 'Publish-TSAVPlanning.ps1') -Windows (Join-Path $ArchiveDirectory 'Windows')

Write-Host "Event Production Planner package created at: $ArchiveDirectory"
