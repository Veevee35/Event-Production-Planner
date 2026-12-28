# Publish the companion UI and illustrated operator references with the Windows application.
param([Parameter(Mandatory)][string]$Windows)
$ErrorActionPreference='Stop'
$Root=Split-Path $PSScriptRoot -Parent
if (!(Test-Path -LiteralPath (Join-Path $Windows 'LiveEventTest.exe'))) { throw "Missing launcher in $Windows" }
$UI=Join-Path $Windows 'ShowPlanner'
# The optional server runs separately. Never package a database, access key,
# certificate, private configuration or a log alongside the deployment kit.
$Server=Join-Path $Windows 'ShowServer'
New-Item -ItemType Directory -Force -Path $Server | Out-Null
python -B (Join-Path $Root 'Build/Pack-Server.py') (Join-Path $Server 'PlannerServer.zip')
if ($LASTEXITCODE) { throw 'Unable to create the optional server kit' }
& (Join-Path $PSScriptRoot 'Build-CrewHost.ps1') -Output $Server
New-Item -ItemType Directory -Force -Path $UI | Out-Null
$Compiler=Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$Sdk=Get-ChildItem -LiteralPath "${env:ProgramFiles(x86)}\Windows Kits\10\UnionMetadata" -Directory | Where-Object {$_.Name -like "10.*" -and (Test-Path "$($_.FullName)\Windows.winmd")} | Sort-Object Name -Descending | Select-Object -First 1
$Facades="${env:ProgramFiles(x86)}\Reference Assemblies\Microsoft\Framework\.NETFramework\v4.8\Facades"
& $Compiler /nologo /nowarn:1701,1685 "/reference:$Sdk\Windows.winmd" /target:winexe /optimize+ /reference:System.Drawing.dll /reference:System.Windows.Forms.dll /reference:System.Runtime.WindowsRuntime.dll "/reference:$Facades\System.Runtime.dll" "/reference:$Facades\System.Runtime.InteropServices.WindowsRuntime.dll" "/out:$UI\PlannerArt.exe" "$Root\Build\ShowPackage\PlannerArt.cs"
if($LASTEXITCODE){throw 'Could not build drawing importer.'}
& $Compiler /nologo /target:winexe /optimize+ /reference:System.Web.Extensions.dll /reference:System.IO.Compression.dll /reference:System.Windows.Forms.dll "/out:$UI\PlannerPackage.exe" "$Root\Build\ShowPackage\PlannerPackage.cs"
if($LASTEXITCODE){throw 'Could not compile the portable production utility.'}
& $Compiler /nologo /target:exe /optimize+ /nowarn:0649 /reference:System.Web.Extensions.dll "/out:$UI\PlannerMail.exe" "$Root\Build\ShowMail\PlannerMail.cs"
if ($LASTEXITCODE) { throw 'Unable to build the crew mail helper' }
$Guide=Join-Path $Windows 'Guide'
$Pack=Join-Path $Windows 'ShowFixtures'
& (Join-Path $PSScriptRoot 'Restore-FixtureModels.ps1')
New-Item -Path $Pack -ItemType Directory -Force | Out-Null
foreach ($File in 'Fixtures.json','Models.bin','Fixtures.csv','OutputRanges.json') {
    Copy-Item -LiteralPath (Join-Path $Root "Build/ShowFixtures/$File") -Destination $Pack -Force
}
$ModelDir=Join-Path $Windows 'TSAVModelTools'
& (Join-Path $Root 'Build/TSAVModelTools/Build.ps1')
New-Item -Path $ModelDir -ItemType Directory -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $Root 'Build/TSAVModelTools/TSAVSketchUp.exe') -Destination $ModelDir -Force
New-Item -Path $UI,$Guide -ItemType Directory -Force | Out-Null
Get-ChildItem -LiteralPath (Join-Path $Root 'Build/ShowPlanner') -File | Where-Object { $_.Extension -in '.css','.js','.html','.png','.wav' } | Copy-Item -Destination $UI -Force
# The bootstrapper embeds the relative path to the internal Unreal executable.
# Preserve its original name as well for existing user shortcuts.
Copy-Item -LiteralPath (Join-Path $Windows 'LiveEventTest.exe') -Destination (Join-Path $Windows 'Event Production Planner.exe') -Force
& python -B (Join-Path $PSScriptRoot 'Installer/brand_launcher.py') (Join-Path $Windows 'Event Production Planner.exe') (Join-Path $Windows 'LiveEventTest.exe')
if ($LASTEXITCODE -ne 0) { throw 'Could not set Windows launcher properties.' }
Get-ChildItem -LiteralPath (Join-Path $Root 'Docs/Guide') -Filter '*.png' -File | Copy-Item -Destination $Guide -Force
# Projects stay local. Only the canned shows created by the development
# validation tools are eligible for distribution with the operator guide.
foreach ($Name in 'Scene-Stack-Practice.tsav','FOH-Cable-Practice.tsav') {
    $Sample = Join-Path $Root "Saved/GeneratedPractice/$Name"
    if (Test-Path -LiteralPath $Sample -PathType Leaf) {
        Copy-Item -LiteralPath $Sample -Destination $Guide -Force
    } else {
        Write-Warning "Generate $Name using Test-TSAVPackage.ps1 -Suite Production before making an installer."
    }
}
$Csv=Join-Path $Root 'Saved/GeneratedPractice/FOH-Cable-Practice.csv'
if (!(Test-Path -LiteralPath $Csv)) { $Csv=Join-Path $Root 'Docs/Guide/FOH-Cable-Practice.csv' }
Copy-Item -LiteralPath $Csv -Destination $Guide -Force
foreach ($Doc in 'Start-Here.html','Scene-Stack.html','Light-Options.html','Audio-catalog.csv','FirstEvent66.md','Workspace65.md','Comms65.md','Studio65.md','Broadcast65.md','Planning65.md','Intercom64.md','Hardware64.md','AV64.md','Company64.md','Reliability64.md','Intercom63.md','Caller63.md','Spatial63.md','Workflow63.md','Readiness63.md','Design62.md','Caller62.md','AV62.md','Intercom62.md','Purchasing62.md','EngineeringTools.md','Standalone.md'){
    Copy-Item -LiteralPath (Join-Path $Root "Docs/$Doc") -Destination $Windows -Force
}
if(!(Test-Path -LiteralPath (Join-Path $Windows 'FixtureReview/Fixtures.html'))){
    Write-Warning 'Run the Development fixture suite with -Render to generate the offline gallery and picker thumbnails.'
}
