# Build a private Windows runtime for the in-app crew service. No Python installation on show PCs.
[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Output, [string]$Work=$env:TSAV_RELEASE_WORK)
$ErrorActionPreference='Stop'
if(!$Work){$Work=Join-Path $PSScriptRoot '../Saved/WindowsRelease'}
$Work=[IO.Path]::GetFullPath($Work)
$Tools=Join-Path $Work 'tools'
$Cache=Join-Path $Work 'CrewHostBuild'
New-Item -ItemType Directory -Force $Cache,$Output|Out-Null
if(!(Test-Path "$Tools\PyInstaller\__main__.py")){
    & python -B -m pip install --disable-pip-version-check --target $Tools --no-compile 'pyinstaller==6.16.0' 'segno==1.6.6' 'cryptography==51.0.1'
    if($LASTEXITCODE){throw 'Unable to prepare Crew packaging dependencies.'}
}
$OldPath=$env:PYTHONPATH
$OldConfig=$env:PYINSTALLER_CONFIG_DIR
try{
    $env:PYTHONPATH="$Tools;$PSScriptRoot\ShowServer"
    $env:PYINSTALLER_CONFIG_DIR="$Cache\cache"
    $Source=Join-Path $PSScriptRoot 'ShowServer'
    $Stamp=(Get-ChildItem "$Source\*.py",$PSCommandPath -File|Sort-Object FullName|Get-FileHash|ForEach-Object Hash) -join ''
    if(!(Test-Path "$Cache\stamp.txt") -or $Stamp -ne (Get-Content "$Cache\stamp.txt" -Raw) -or !(Test-Path "$Cache\dist\PlannerCrew.exe")){
        & python -B -m PyInstaller --noconfirm --onefile --noupx --name PlannerCrew --paths $Tools --specpath $Cache --distpath "$Cache\dist" --workpath "$Cache\build" --exclude-module tkinter --exclude-module numpy --exclude-module PIL --exclude-module matplotlib --exclude-module scipy --exclude-module setuptools --exclude-module pip --exclude-module pytest --exclude-module IPython --exclude-module PyQt5 --exclude-module PySide6 "$Source\crew_host.py"
        if($LASTEXITCODE){throw 'Unable to build the Crew runtime.'}
        Set-Content "$Cache\stamp.txt" -Value $Stamp -NoNewline
    }
    Copy-Item -LiteralPath "$Cache\dist\PlannerCrew.exe" -Destination $Output -Force
}finally{
    $env:PYTHONPATH=$OldPath
    $env:PYINSTALLER_CONFIG_DIR=$OldConfig
}
