param(
    [string] $ArchiveDirectory,
    [ValidateRange(15, 1800)] [int] $TimeoutSeconds = 300,
    [switch] $Render,
    [ValidateSet('All','Phase2','Events','Fixtures','Production')] [string] $Suite = 'All'
)
$ErrorActionPreference = 'Stop'
# A full fixture sheet pass renders over 5,300 frames. Allow time on a busy GPU.
$DefaultTimeout = -not $PSBoundParameters.ContainsKey('TimeoutSeconds')
$TsavRoot = Split-Path -Parent $PSScriptRoot
if (-not $ArchiveDirectory) { $ArchiveDirectory = Join-Path $TsavRoot 'Saved\Packages\TSAV59Live' }
$TsavExe = Join-Path $ArchiveDirectory 'Windows\LiveEventTest\Binaries\Win64\LiveEventTest.exe'
if (-not (Test-Path -LiteralPath $TsavExe)) { throw "Build a Development package first. Executable not found at $TsavExe" }
$TsavReview = Join-Path $TsavRoot ('Saved\NativePackageReview\Run-' + [guid]::NewGuid().ToString('N'))
Write-Host "Checking standalone in $TsavReview"

# Compare the audience floor and chairs in the same camera view. Read the
# room, outside the LED displays and stage wash, rather than the UI readouts.
function Get-TsavHouseBrightness([string] $Path) {
    Add-Type -AssemblyName System.Drawing
    $Image = [System.Drawing.Bitmap]::new($Path)
    try {
        $Samples = @(0.0, 0.0)
        $Count = 0
        for ($Y = [int]($Image.Height * .77); $Y -lt $Image.Height * .97; $Y += 5) {
            for ($X = [int]($Image.Width * .05); $X -lt $Image.Width * .34; $X += 5) {
                $Samples[0] += $Image.GetPixel($X,$Y).G
                $Samples[1] += $Image.GetPixel(($Image.Width - 1 - $X),$Y).G
                $Count++
            }
        }
        [pscustomobject]@{ Left = $Samples[0] / $Count; Right = $Samples[1] / $Count }
    } finally {
        $Image.Dispose()
    }
}

# The Conference detail shot crosses a black curtain. Detect trails behind the
# lectern, and require a bright subject so a blank feed cannot pass the check.
function Test-TsavVideoMotion([string] $Directory, [bool] $Sharp) {
    Add-Type -AssemblyName System.Drawing
    $Held = [System.Drawing.Bitmap]::new("$Directory\Held.png")
    try {
        $Moving = [System.Drawing.Bitmap]::new("$Directory\Moving.png")
        try {
            $Trail = $Detail = $Changed = 0
            for ($Y = 420; $Y -lt 683; $Y += 2) {
                for ($X = 610; $X -lt 870; $X += 2) {
                    $A = [int]$Moving.GetPixel($X,$Y).G
                    $B = [int]$Held.GetPixel($X,$Y).G
                    if ($X -lt 739 -and $B -lt 5 -and $A -gt 15) { $Trail++ }
                    if ($A -gt 150 -and $B -gt 150) { $Detail++ }
                    if ([Math]::Abs($A - $B) -gt 25) { $Changed++ }
                }
            }
            Write-Host "Pan vs held frame in $Directory. Trail $Trail, bright subject $Detail, changed $Changed."
            if ($Trail -gt 75 -or $Detail -lt 800 -or ($Sharp -and $Changed -gt 120)) {
                throw "Video motion check failed. Compare Moving.png and Held.png in $Directory."
            }
        } finally { $Moving.Dispose() }
    } finally { $Held.Dispose() }
}

function Invoke-TsavPackageTest {
    param([string] $Name, [string[]] $Expected, [string[]] $Options, [switch] $UseGPU)
    $TestRoot = Join-Path $TsavReview $Name
    New-Item -ItemType Directory -Path $TestRoot -Force | Out-Null
    $TestLog = Join-Path $TestRoot 'Runtime.log'
    $TestArgs = @('-Unattended', '-NoSound', '-NoSplash', '-windowed', '-ResX=1600', '-ResY=900',
        ('-abslog="' + $TestLog + '"'), ('-UserDir="' + $TestRoot + '"')) + $Options
    if ($UseGPU) { $TestArgs += @('-RenderOffscreen','-nopsoPrecache','-NoShaderPipelineCache','-ini:Engine:[SystemSettings]:r.PSOPrecaching=0') } else { $TestArgs += '-NullRHI' }
    $TestProcess = Start-Process -FilePath $TsavExe -ArgumentList $TestArgs -WorkingDirectory (Split-Path $TsavExe) -WindowStyle Hidden -PassThru
    $WaitSeconds = if ($DefaultTimeout -and $UseGPU -and $Name -eq 'Fixtures') { 1200 } else { $TimeoutSeconds }
    if (-not $TestProcess.WaitForExit($WaitSeconds * 1000)) {
        Stop-Process -Id $TestProcess.Id
        throw "$Name timed out. See $TestLog"
    }
    $TestText = Get-Content -LiteralPath $TestLog -Raw
    if ($TestText -match 'non-external Texture2D sampler[^\r\n]*M_TSAV_LEDCanvasVideo') {
        throw "$Name used an incompatible LED video sampler. See $TestLog"
    }
    if ($TestText -match '(?:SkipPackage:|Failed to find object)[^\r\n]*/Engine/WebBrowser/WebTexture_') {
        throw "$Name is missing packaged browser materials. See $TestLog"
    }
    if ($TestProcess.ExitCode -ne 0 -or $TestText -match 'TSAV_PHASE2_VALIDATION_FAILURE|TSAV_EVENTS_FAIL|TSAV_FIXTURE_AUDIT_FAIL|Fatal error:|Error: Ensure condition failed') {
        throw "$Name failed. See $TestLog"
    }
    foreach ($Marker in $Expected) {
        if (-not $TestText.Contains($Marker)) { throw "Missing result $Marker. See $TestLog" }
    }
    if ($UseGPU) {
        $Image = switch ($Name) {
            'SceneStack' {'SceneStack.png'}
            'Timeline' {'Timeline.png'}
            'Settings' {'Settings.png'}
            'CameraControl' {'Switcher.png'}
            'PortMap' {'Switcher.png'}
            'PixelMap' {'Switcher.png'}
            'CustomSeating' {'Switcher.png'}
            'CameraLectern' {'Switcher.png'}
            'Multiview' {'Multiview.png'}
            'GoboThrow' {'GoboThrow.png'}
            'GoboObserver' {'GoboObserver.png'}
            'GoboCompact' {'GoboCompact.png'}
            'GoboFallback' {'GoboFallback.png'}
            'GoboSVG' {'GoboSVG.png'}
            'ProgramFeed' {'TSAVScreens66.png'}
            'FirstEvent' {'Opening66.png'}
            'VideoMotion' {'Moving.png'}
            'SharpVideo' {'Moving.png'}
            'ArtPanel' {'ArtNet.png'}
            'LightBox' {'BoxSelect.png'}
            'Fixtures' {'Fixtures.html'}
            'Workbench' {'Inspector.png'}
            'HousePanel' {'LightConsole.png'}
            'ShowPlanner' {'ShowPlanner.png'}
            'Schedule' {'ShowPlanner.png'}
            'WireMap' {'ShowPlanner.png'}
            'Picker' {'Picker.png'}
            default {'Workspace.png'}
        }
        if ($Image -and -not (Get-ChildItem -LiteralPath $TestRoot -Recurse -File -Filter $Image)) { throw "Missing $Image. See $TestLog" }
        if ($Name -eq 'FirstEvent') {
            foreach ($View in 'Advanced67','Guests67','Stage67','Review67','Chase67','LightShow67','Switcher67','Entrance67','Crossing67','Podium66') {
                if (-not (Test-Path -LiteralPath "$TestRoot\Saved\$View.png")) { throw "Missing $View. See $TestLog" }
            }
        }
        if ($Name -in 'VideoMotion','SharpVideo') {
            Test-TsavVideoMotion "$TestRoot\Saved" ($Name -eq 'SharpVideo')
        }
        if ($Name -eq 'HouseGrid') {
            $Split = Get-TsavHouseBrightness "$TestRoot\Saved\Audience.png"
            $Dim = Get-TsavHouseBrightness "$TestRoot\Saved\Master.png"
            $Zones = Get-TsavHouseBrightness "$TestRoot\Saved\Zones.png"
            Write-Host "Audience brightness at full master $Split, at 25% master $Dim, after changing zones $Zones"
            if ($Split.Right -lt ($Dim.Right + 3) -or $Zones.Left -lt ($Split.Left + 3) -or $Zones.Right -gt ($Split.Right - 3)) {
                throw "The rendered audience failed to follow the house master or zones. See $TestRoot\Saved"
            }
        }
        if ($Name -in 'Conference','Concert','Worship','Banquet') {
            foreach ($View in 'Audience.png','Plan.png') {
                if (-not (Test-Path -LiteralPath (Join-Path $TestRoot "Saved\$View"))) { throw "Missing $View. See $TestLog" }
            }
        }
    }
    Write-Host "Passed $Name. Log in $TestLog"
}

if ($Suite -in 'All','Phase2') {
    Invoke-TsavPackageTest 'Phase2' @('CODEX_TSAV_PHASE2_COMMAND_PERSISTENCE_SUCCESS', 'CODEX_TSAV_VIDEO_SWITCHER_CAMERA_VISCA_SUCCESS',
        'TSAV_CAMERA_RESTORE_PASS cameras=12 routes=1 layout=1',
        'CODEX_TSAV_LED_RUNTIME_CONFIGURATOR_VIDEO_SUCCESS', 'CODEX_TSAV_LED_FULLSCREEN_CONFIGURATOR_SUCCESS',
        'CODEX_TSAV_PROJECT_RECOVERY_SUCCESS','TSAV_CHECKPOINT_PASS', 'TSAV_PIXEL_MAP_PASS', 'TSAV_LED_DRAFT_WORKFLOW_SUCCESS', 'TSAV_LED_POWER_SUPPORT_SUCCESS', 'TSAV_LED_RIG_PASS','TSAV_GLOBAL_UNITS_PASS', 'TSAV_PACK_PICKER_PASS', 'TSAV_WORKSPACE_PASS','TSAV_ARITHMETIC_PASS','TSAV_WINDOW_BAR_PASS','TSAV_SIDEBAR_PASS','TSAV_CUSTOM_PICKER_PASS','TSAV_CABLE_VIEW_PASS','TSAV_BACKDROP_EDITOR_PASS','TSAV_LED_PANEL_EDIT_PASS') @('-ExecCmds=tsav.ValidatePhase2AndQuit')
}
if ($Suite -in 'All','Production') {
    Invoke-TsavPackageTest 'Drape' @('TSAV_DRAPE_PASS') @('-ExecCmds=tsav.ValidateDrapeAndQuit')
    Invoke-TsavPackageTest 'Selection' @('TSAV_SELECTION_PASS') @('-ExecCmds=tsav.ValidateSelectionAndQuit')
    Invoke-TsavPackageTest 'Cable' @('TSAV_CABLE_PASS','TSAV_PRERUN_PASS advanced=0','TSAV_PRERUN_PASS advanced=1','TSAV_CABLE_VISIBILITY_PASS') @('-TSAVCableQA')
    if ($Render) {
        Invoke-TsavPackageTest 'Workbench' @('TSAV_WORKBENCH_PASS','TSAV_TEAR_OFF_PASS','TSAV_MULTIWINDOW_PASS','TSAV_CONSOLE_AIM_WINDOW_PASS','TSAV_TAB_GROUPS_PASS','TSAV_LIGHT_PATCH_PASS','TSAV_VENUE_DMX_PASS') @('-TSAVWorkbenchQA') -UseGPU
        Invoke-TsavPackageTest 'HousePanel' @('TSAV_WORKBENCH_PASS','TSAV_HOUSE_PANEL_PASS','TSAV_HOUSE_FADERS_PASS','TSAV_HOUSE_SHORTCUTS_PASS') @('-TSAVWorkbenchQA','-TSAVHousePanel') -UseGPU
        Invoke-TsavPackageTest 'HouseGrid' @('TSAV_HOUSE_READY','TSAV_WORKSPACE_SCREEN') @('-TSAVSample=Conference','-TSAVScreens','-TSAVHouseGrid','-TSAVHouseSplit','-TSAVHouseFaders') -UseGPU
        Invoke-TsavPackageTest 'WireMap' @('TSAV_MAP_PASS','TSAV_UNIT_WINDOW_PASS') @('-TSAVFeet','-TSAVPlannerQA','-TSAVPlannerWindowQA','-TSAVWireMapQA','-TSAVUnitWindowQA') -UseGPU
        Invoke-TsavPackageTest 'GoboThrow' @('TSAV_GOBO_THROW_PASS') @('-TSAVGoboThrow') -UseGPU
        Invoke-TsavPackageTest 'GoboObserver' @('TSAV_GOBO_OBSERVER_PASS') @('-TSAVGoboThrow','-TSAVGoboObserver') -UseGPU
        Invoke-TsavPackageTest 'GoboCompact' @('TSAV_GOBO_COMPACT_PASS meters=3.8 cameraFeet=500.0') @('-TSAVGoboThrow','-TSAVGoboCompact') -UseGPU
        Invoke-TsavPackageTest 'GoboFallback' @('TSAV_GOBO_FALLBACK_PASS meters=3.8 cameraFeet=500.0') @('-TSAVGoboThrow','-TSAVGoboFallback') -UseGPU
        Invoke-TsavPackageTest 'GoboSVG' @('TSAV_GOBO_SVG_PASS meters=45.0 cameraFeet=500.0') @('-TSAVGoboThrow','-TSAVGoboSVG') -UseGPU
        Invoke-TsavPackageTest 'ArtPanel' @('TSAV_ART_PANEL_PASS') @('-TSAVArtPanelQA') -UseGPU
        Invoke-TsavPackageTest 'SceneStack' @('TSAV_STACK_PANEL_PASS','TSAV_STACK_STABLE_PASS','TSAV_SCENE_COPY_PASS','TSAV_PROGRAMMER_FADERS_PASS','TSAV_BLIND_PANEL_PASS') @('-TSAVStackPanelQA') -UseGPU
        Invoke-TsavPackageTest 'Settings' @('TSAV_SAMPLE_READY Conference','TSAV_SETTINGS_PASS','TSAV_PRODUCTION_TOOLS_PASS') @('-TSAVSample=Conference','-TSAVScreens','-TSAVSettingsQA') -UseGPU
        Invoke-TsavPackageTest 'Timeline' @('TSAV_TIMELINE_PASS','TSAV_SYNC_REPORT_PASS','TSAV_HOLD_PASS','TSAV_FIXED_LIGHT_PASS','TSAV_PROP_PASS','TSAV_TIMELINE_MEDIA_PASS','TSAV_BLOCKING_INPUT_PASS','TSAV_BLOCKING_PASS','TSAV_FREE_CAMERA_PASS','TSAV_FREE_CAMERA_LOCK_PASS','TSAV_CAMERA_MOVES_PASS','TSAV_DUAL_CAMERA_PASS') @('-TSAVTimelineQA') -UseGPU
        if (!(Test-Path -LiteralPath (Join-Path $TsavReview 'Timeline\Saved\Blocking.png'))) { throw 'Missing Blocking review image' }
        if (!(Test-Path -LiteralPath (Join-Path $TsavReview 'Timeline\Saved\FreeCamera.png'))) { throw 'Missing free camera review image' }
        if (!(Test-Path -LiteralPath (Join-Path $TsavReview 'Timeline\Saved\FreeCameraLocked.png'))) { throw 'Missing locked camera review image' }
        if (!(Test-Path -LiteralPath (Join-Path $TsavReview 'Timeline\Saved\CameraMoves.png'))) { throw 'Missing camera moves review image' }
        Invoke-TsavPackageTest 'Uplights' @('TSAV_WORKSPACE_SCREEN') @('-TSAVWelcome','-TSAVScreens','-TSAVAdvancedPanel=Lighting','-TSAVUplights=24') -UseGPU
        Invoke-TsavPackageTest 'LightBox' @('TSAV_BOX_PASS','TSAV_POV_ZOOM_PASS') @('-TSAVBoxQA') -UseGPU
        Invoke-TsavPackageTest 'WizardUnits' @('TSAV_WIZARD_UNITS_PASS') @('-TSAVWelcome','-TSAVScreens','-TSAVAdvancedPanel=Audio','-TSAVWizardUnitsQA') -UseGPU
    }
    Invoke-TsavPackageTest 'ArtNet' @('TSAV_ARTNET_PASS') @('-TSAVArtNetQA')
    Invoke-TsavPackageTest 'ArtSession' @('TSAV_ART_SESSION_PASS') @('-TSAVArtSessionQA')
    Invoke-TsavPackageTest 'Scenes' @('TSAV_SCENES_PASS','TSAV_SCENE_HOUSE_PASS','TSAV_SCENE_BLIND_PASS','independent=1','stackundo=1') @('-ExecCmds=tsav.ValidateScenesAndQuit')
    Invoke-TsavPackageTest 'Practice' @('TSAV_PRACTICE_PASS','scenes=8 stacks=2 chase=1') @('-ExecCmds=tsav.PracticeScenesAndQuit')
    Invoke-TsavPackageTest 'Stage' @('TSAV_STAGE_PASS','TSAV_STAGE_CARRY_PASS','TSAV_STAGE_SKIRTS_PASS') @('-ExecCmds=tsav.ValidateStageAndQuit')
    Invoke-TsavPackageTest 'F34' @('TSAV_F34_PASS','TSAV_F34_UNITS_PASS') @('-ExecCmds=tsav.ValidateF34AndQuit')
    Invoke-TsavPackageTest 'Imports' @('TSAV_ROOM_SEATING_PASS','TSAV_IMPORT_PASS','TSAV_ROOM_SURFACES_PASS','cardinalWalls=4 customYaw=1','TSAV_CEILING_CHAINS_PASS','TSAV_ROOM_PLACEMENT_PASS') @('-ExecCmds=tsav.ValidateImportsAndQuit')
    Invoke-TsavPackageTest 'Audio' @('TSAV_AUDIO_PASS','TSAV_PA_ANGLES_PASS','TSAV_PA_HOISTS_PASS') @('-ExecCmds=tsav.ValidateAudioAndQuit')
    Invoke-TsavPackageTest 'LightTools' @('TSAV_LIGHT_TOOLS_PASS','TSAV_FIXTURE_SHARING_PASS','TSAV_SVG_GOBO_PASS','TSAV_MIXED_FADERS_PASS','TSAV_LIGHT_CONSOLE_PASS','TSAV_CHASE_PASS','outputLanes=6','TSAV_GROUP_AIM_PASS','TSAV_GROUP_LOOK_PASS','TSAV_AIM_MODES_PASS','TSAV_COLOR_EFFECTS_PASS','TSAV_CONSOLE_RANGES_PASS','TSAV_CONSOLE_CTRL_PASS','TSAV_GOBO_RANGE_PASS','TSAV_CONSOLE_AIM_PASS','TSAV_HOUSE_PASS') @('-ExecCmds=tsav.ValidateLightToolsAndQuit')
    if ($Render) { Invoke-TsavPackageTest 'Schedule' @('TSAV_SCHEDULE_PASS','TSAV_OPERATIONS_PASS','TSAV_TEAM_PASS','TSAV_FIELD_PASS','TSAV_WORKFLOW_PASS','TSAV_OFFICE_PASS','TSAV_PROJECT_REVIEW_PASS','TSAV_SCHEDULE_CAPTURE') @('-TSAVPlannerQA','-TSAVScheduleQA') -UseGPU }
    if ($Render) { Invoke-TsavPackageTest 'ShowPlanner' @('TSAV_PLANNER_GEOMETRY_PASS','TSAV_CREW_REVIEW_PASS','TSAV_FLOOR_PASS','TSAV_ENGINEERING_PASS','TSAV_IMPACT_PASS','TSAV_DESIGN_CHECKS_PASS','TSAV_PLANNER_WINDOW_PASS','TSAV_DEPARTMENT_WINDOW_PASS','TSAV_PLANNER_TAB_PASS') @('-TSAVPlannerQA','-TSAVPlannerWindowQA') -UseGPU }
    Invoke-TsavPackageTest 'Production' @('TSAV_PLANNER_PASS') @('-TSAVPlannerQA')
}
if ($Suite -in 'All','Events') {
    Invoke-TsavPackageTest 'CabinetGeometry' @('Test Completed. Result={Success} Name={CabinetGeometry}') @('"-ExecCmds=Automation RunTests TSAV.LED.CabinetGeometry;Quit"','"-TestExit=Automation Test Queue Empty"')
    Invoke-TsavPackageTest 'Events' @('TSAV_LAYOUTS_PASS tests=120 formats=12 maxGuests=20000', 'TSAV_EVENTS_PASS presets=4 tests=5','TSAV_EDIT_SHOW_PASS','TSAV_ADVANCED_PASS','TSAV_EVENT_OPTIONS_PASS','TSAV_STAGE_CONTENTS_PASS','TSAV_CAMERA_RISERS_PASS','TSAV_CAMERA_SUPPORTS_PASS','TSAV_CAMERA_RISER_EDIT_PASS','TSAV_CONFIDENCE_PASS','TSAV_SEATING_BLOCKS_PASS','TSAV_FOH_TABLES_PASS','TSAV_UPLIGHTS_PASS','TSAV_UPLIGHT_MOVE_PASS','TSAV_UPLIGHT_AIM_PASS','TSAV_UPLIGHT_UNIFORM_PASS','TSAV_PROJECTION_SIDES_PASS','TSAV_FOH_STAIRS_PASS','TSAV_DRAPE_WASH_PASS','TSAV_BACKDROP_PASS','TSAV_BACKDROP_RIG_SUCCESS','TSAV_BACKDROP_ANCHOR_PASS','TSAV_DECK_BACKDROP_PASS','png=1 jpeg=1') @('-ExecCmds=tsav.ValidateEventsAndQuit')
    if ($Render) {
        Invoke-TsavPackageTest 'FirstEvent' @('TSAV_FIRST66_PASS') @('-TSAVFirst66QA') -UseGPU
        Invoke-TsavPackageTest 'ProgramFeed' @('TSAV_NDI_PROGRAM_OFFLINE_PASS','TSAV_EXTERNAL_INPUTS_PASS','TSAV_SPOUT_OFFLINE_PASS','TSAV_NDI_RECEIVE_SUPPORT','TSAV_CONFIDENCE_PASS','TSAV_PRIVATE_PROMPT_PASS','TSAV_CONTENT_PROOF_PASS','TSAV_SCREEN_PATTERNS_PASS patterns=23','TSAV_EVENTS_PASS') @('-ExecCmds=tsav.ValidateEventsAndQuit') -UseGPU
        Invoke-TsavPackageTest 'VideoMotion' @('TSAV_SAMPLE_READY Conference','TSAV_MOTION_PASS') @('-TSAVSample=Conference','-TSAVVideoMotionQA') -UseGPU
        Invoke-TsavPackageTest 'SharpVideo' @('TSAV_SAMPLE_READY Conference','TSAV_MOTION_PASS') @('-TSAVSample=Conference','-TSAVVideoMotionQA','-TSAVSharpVideoQA') -UseGPU
        Invoke-TsavPackageTest 'EditShow' @('TSAV_SAMPLE_READY Conference','TSAV_STARTUP_WINDOW_PASS builder=3 prompt=3 unsaved=1','TSAV_WINDOW_CLOSE_PASS editor=1 unsaved=1') @('-TSAVSample=Conference','-TSAVScreens','-TSAVTitleQA') -UseGPU
        Invoke-TsavPackageTest 'Welcome' @('TSAV_WORKSPACE_SCREEN') @('-TSAVWelcome','-TSAVScreens') -UseGPU
        Invoke-TsavPackageTest 'FOHStairs' @('TSAV_WORKSPACE_SCREEN') @('-TSAVWelcome','-TSAVScreens','-TSAVAdvancedPanel=FOH','-TSAVFOHStage') -UseGPU
        $Backdrop = @('-TSAVWelcome','-TSAVScreens','"-TSAVAdvancedPanel=LED backdrop"','-TSAVBackdropCurve','-TSAVDrape','-TSAVDrapeWidth=1370','-TSAVUplights=32','-TSAVSideOffset=91.44')
        Invoke-TsavPackageTest 'Backdrop' @('TSAV_WORKSPACE_SCREEN') $Backdrop -UseGPU
        Invoke-TsavPackageTest 'BackdropEditor' @('TSAV_WORKSPACE_SCREEN','TSAV_CABINET_POINTER_PASS') ($Backdrop + @('-TSAVBackdropEditor','-TSAVCabinetDragQA')) -UseGPU
        Invoke-TsavPackageTest 'BackdropRig' @('TSAV_WORKSPACE_SCREEN') ($Backdrop + '-TSAVBackdropFlown') -UseGPU
        Invoke-TsavPackageTest 'UplightMap' @('TSAV_WORKSPACE_SCREEN','TSAV_UPLIGHT_MAP_PASS','TSAV_MAP_POINTER_PASS') @('-TSAVWelcome','-TSAVScreens','-TSAVAdvancedPanel=Lighting','-TSAVUplights=32','-TSAVMapQA') -UseGPU
        Invoke-TsavPackageTest 'QuickMap' @('TSAV_WORKSPACE_SCREEN','TSAV_UPLIGHT_MAP_PASS','TSAV_MAP_POINTER_PASS') @('-TSAVWelcome','-TSAVScreens','-TSAVQuickLights','-TSAVUplights=32','-TSAVMapQA') -UseGPU
        Invoke-TsavPackageTest 'ProjectionSides' @('TSAV_WORKSPACE_SCREEN') @('-TSAVWelcome','-TSAVScreens','-TSAVAdvancedPanel=Video','-TSAVProjectionSides') -UseGPU
        Invoke-TsavPackageTest 'ConfidenceMap' @('TSAV_WORKSPACE_SCREEN','TSAV_CONFIDENCE_MAP_PASS') @('-TSAVWelcome','-TSAVScreens','-TSAVAdvancedPanel=Video','-TSAVConfidenceMapQA') -UseGPU
        Invoke-TsavPackageTest 'ConfidenceView' @('TSAV_SAMPLE_READY Concert','TSAV_WORKSPACE_SCREEN') @('-TSAVSample=Concert','-TSAVScreens','-TSAVConfidenceView','-TSAVSwitchView') -UseGPU
        Invoke-TsavPackageTest 'CameraControl' @('TSAV_SAMPLE_READY Concert','TSAV_SWITCHER_PAD_PASS','TSAV_CAMERA_SENSITIVITY_PASS','TSAV_CAMERA_MONITOR_PASS','TSAV_CAMERA_FALLBACK_PASS','TSAV_CAMERA_RESUME_PASS','TSAV_AUTOFOCUS_PASS','TSAV_WORKSPACE_SCREEN') @('-TSAVSample=Concert','-TSAVScreens','-TSAVConfidenceView','-TSAVSwitchView','-TSAVCameraControlQA') -UseGPU
        Invoke-TsavPackageTest 'PortMap' @('TSAV_PORT_PATCH_PASS','TSAV_MAP_EDITOR_PASS','TSAV_WORKSPACE_SCREEN') @('-TSAVSample=Conference','-TSAVScreens','-TSAVSwitchView','-TSAVPortQA') -UseGPU
        Invoke-TsavPackageTest 'CustomSeating' @('TSAV_FURNITURE_PASS','TSAV_WORKSPACE_SCREEN') @('-TSAVSample=Conference','-TSAVScreens','-TSAVSwitchView','-TSAVSeatingQA') -UseGPU
        Invoke-TsavPackageTest 'PixelMap' @('TSAV_PORT_PATCH_PASS','TSAV_MAP_EDITOR_PASS','TSAV_WORKSPACE_SCREEN') @('-TSAVSample=Conference','-TSAVScreens','-TSAVSwitchView','-TSAVPixelsQA') -UseGPU
        Invoke-TsavPackageTest 'CameraLectern' @('TSAV_SAMPLE_READY Conference','TSAV_CAMERA_MONITOR_PASS','TSAV_CAMERA_LECTERN_PASS','TSAV_WORKSPACE_SCREEN') @('-TSAVSample=Conference','-TSAVScreens','-TSAVSwitchView','-TSAVCameraControlQA','-TSAVLecternQA') -UseGPU
        Invoke-TsavPackageTest 'Multiview' @('TSAV_SAMPLE_READY Concert','TSAV_MULTIVIEW_ORDER_PASS','TSAV_MULTIVIEW_SELECTION_PASS','TSAV_MULTIVIEW_CONTROL_PASS','TSAV_CAMERA_OPERATIONS_PASS','TSAV_FOCUS_PULL_PASS','TSAV_STANDBY_PASS','TSAV_WORKSPACE_SCREEN') @('-TSAVSample=Concert','-TSAVScreens','-TSAVMultiviewQA') -UseGPU
        Invoke-TsavPackageTest 'CameraMap' @('TSAV_WORKSPACE_SCREEN','TSAV_CAMERA_MAP_PASS') @('-TSAVWelcome','-TSAVScreens','-TSAVAdvancedPanel=Video','-TSAVUplights=24','-TSAVCameraMapQA') -UseGPU
        Invoke-TsavPackageTest 'CameraQuick' @('TSAV_WORKSPACE_SCREEN','TSAV_CAMERA_MAP_PASS') @('-TSAVWelcome','-TSAVScreens','-TSAVCameraMapQA') -UseGPU
        foreach ($Example in @('Conference','Concert','Worship','Banquet')) {
            $Flags=@("-TSAVSample=$Example",'-TSAVScreens')
            if ($Example -eq 'Conference') { $Flags+='-TSAVPodium' }
            Invoke-TsavPackageTest $Example @("TSAV_SAMPLE_READY $Example",'TSAV_WORKSPACE_SCREEN','TSAV_IMAGE_SAVED') $Flags -UseGPU
            if ($Example -eq 'Conference' -and !(Test-Path "$TsavReview\Conference\Saved\Podium.png")) { throw 'Missing podium close-up' }
        }
    }
}
if ($Suite -in 'All','Fixtures') {
    $FixtureArgs = @('-ExecCmds=tsav.ValidateFixturesAndQuit')
    if ($Render) { $FixtureArgs += '-TSAVFixtureSheets' }
    Invoke-TsavPackageTest 'Fixtures' @('TSAV_FIXTURE_AUDIT_PASS','TSAV_OUTPUT_REVIEW') $FixtureArgs -UseGPU:$Render
    if ($Render) {
        # The same captures power the standalone picker and offline inspection gallery.
        $Generated = Join-Path $TsavReview 'Fixtures\Saved\FixtureReview'
        $Published = Join-Path $ArchiveDirectory 'Windows\FixtureReview'
        $FixtureRows = @(Import-Csv -LiteralPath (Join-Path $Generated 'Fixtures.csv'))
        $Pages = @(Get-ChildItem -LiteralPath $Generated -File -Filter 'Fixtures-*.png')
        if ($FixtureRows.Count -lt 1 -or $Pages.Count -ne [Math]::Ceiling($FixtureRows.Count/64)) {
            throw "Incomplete fixture sheets in $Generated"
        }
        New-Item -ItemType Directory -Path $Published -Force | Out-Null
        Get-ChildItem -LiteralPath $Generated -File | Copy-Item -Destination $Published -Force
        Invoke-TsavPackageTest 'Picker' @("TSAV_PREVIEWS_READY pages=$($Pages.Count) rows=$($FixtureRows.Count)", 'Picker.png') @('-TSAVPicker', '-TSAVScreens') -UseGPU
        if (-not (Test-Path -LiteralPath (Join-Path $TsavReview 'Picker\Saved\Picker.png'))) { throw 'Missing picker image' }
    }
}

if ($Suite -in 'Production','All') {
    $Examples = Join-Path $TsavRoot 'Saved\GeneratedPractice'
    $ExampleGuide = Join-Path $ArchiveDirectory 'Windows\Guide'
    New-Item -ItemType Directory -Force -Path $Examples,$ExampleGuide | Out-Null
    foreach ($Example in 'Practice\Saved\Scene-Stack-Practice.tsav','Cable\Saved\FOH-Cable-Practice.tsav') {
        $Source = Join-Path $TsavReview $Example
        if (!(Test-Path -LiteralPath $Source -PathType Leaf)) { throw "Practice show was not generated: $Example" }
        Copy-Item -LiteralPath $Source -Destination $Examples -Force
        Copy-Item -LiteralPath $Source -Destination $ExampleGuide -Force
    }
    # The synthetic shows receive new route IDs whenever they are generated.
    # Export the matching schedule without touching the published tutorial sample.
    $OldGuide=$env:TSAV_GENERATED_GUIDE
    $OldRefresh=$env:TSAV_REFRESH_CABLE_CSV
    try {
        $env:TSAV_GENERATED_GUIDE=$Examples
        $env:TSAV_REFRESH_CABLE_CSV='1'
        & node --test (Join-Path $TsavRoot 'Build/ShowPlannerTests/preruns.test.js')
        if ($LASTEXITCODE) { throw 'Generated cable plan failed schedule checks.' }
        Copy-Item -LiteralPath (Join-Path $Examples 'FOH-Cable-Practice.csv') -Destination $ExampleGuide -Force
    } finally {
        $env:TSAV_GENERATED_GUIDE=$OldGuide
        $env:TSAV_REFRESH_CABLE_CSV=$OldRefresh
    }
}
# Publish only screenshots generated by a completed test run.
if ($Render) {
    $Windows = Join-Path $ArchiveDirectory 'Windows'
    $Guide = Join-Path $Windows 'Guide'
    New-Item -ItemType Directory -Force -Path $Guide | Out-Null
    Copy-Item -LiteralPath (Join-Path $TsavRoot 'Docs\Standalone.md') -Destination $Windows -Force
    if ($Suite -in 'Production','All') {
        Copy-Item -LiteralPath (Join-Path $TsavReview 'Schedule\Saved\ShowPlanner.png') -Destination (Join-Path $Guide 'Calendar.png') -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'HousePanel\Saved\LightConsole.png') -Destination (Join-Path $Guide 'HouseLights.png') -Force
        foreach ($Shot in 'LightConsole','LightPatch') {
            Copy-Item -LiteralPath (Join-Path $TsavReview "Workbench\Saved\$Shot.png") -Destination $Guide -Force
        }
        Copy-Item -LiteralPath (Join-Path $TsavReview 'SceneStack\Saved\SceneStack.png') -Destination $Guide -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'Timeline\Saved\Timeline.png') -Destination $Guide -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'Timeline\Saved\Blocking.png') -Destination $Guide -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'Timeline\Saved\FreeCamera.png') -Destination $Guide -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'Timeline\Saved\FreeCameraLocked.png') -Destination $Guide -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'Timeline\Saved\CameraMoves.png') -Destination $Guide -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'Settings\Saved\Settings.png') -Destination $Guide -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'SceneStack\Saved\BlindEdit.png') -Destination $Guide -Force
    }
    if ($Suite -in 'Events','All') {
        Copy-Item -LiteralPath (Join-Path $TsavReview 'CameraControl\Saved\Switcher.png') -Destination (Join-Path $Guide 'CameraControl.png') -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'Multiview\Saved\Multiview.png') -Destination $Guide -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'ConfidenceView\Saved\Switcher.png') -Destination $Guide -Force
        foreach ($Example in @('Conference','Concert','Worship','Banquet')) {
            $ImageFolder = Join-Path $TsavReview "$Example\Saved\TSAV Projects\Images"
            $Images = @(Get-ChildItem -LiteralPath $ImageFolder -Filter '*.png' -File)
            if ($Images.Count -ne 1) { throw "Expected a clean PNG export for $Example." }
            Copy-Item -LiteralPath $Images[0].FullName -Destination (Join-Path $Guide "$Example.png") -Force
        }
        Copy-Item -LiteralPath (Join-Path $TsavReview 'Conference\Saved\Workspace.png') -Destination $Guide -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'EditShow\Saved\Workspace.png') -Destination (Join-Path $Guide 'EditShow.png') -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'Welcome\Saved\Workspace.png') -Destination (Join-Path $Guide 'Welcome.png') -Force
        Copy-Item -LiteralPath (Join-Path $TsavReview 'FOHStairs\Saved\Workspace.png') -Destination (Join-Path $Guide 'FOH.png') -Force
        foreach ($View in 'Backdrop','BackdropEditor','BackdropRig','UplightMap','CameraMap','ConfidenceMap','ConfidenceView','ProjectionSides') {
            Copy-Item -LiteralPath (Join-Path $TsavReview "$View\Saved\Workspace.png") -Destination (Join-Path $Guide "$View.png") -Force
        }
        Copy-Item -LiteralPath (Join-Path $TsavReview 'Banquet\Saved\Plan.png') -Destination (Join-Path $Guide 'BanquetPlan.png') -Force
    }
    if ($Suite -in 'Fixtures','All') {
        Copy-Item -LiteralPath (Join-Path $TsavReview 'Picker\Saved\Picker.png') -Destination $Guide -Force
    }
    if ((Test-Path (Join-Path $Guide 'Welcome.png')) -and (Test-Path (Join-Path $Guide 'Picker.png'))) {
        Copy-Item -LiteralPath (Join-Path $TsavRoot 'Docs\Start-Here.html') -Destination $Windows -Force
    }
}
