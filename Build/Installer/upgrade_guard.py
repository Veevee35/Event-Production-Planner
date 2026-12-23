"""Compile the embedded MSI check with the same Windows C++ tools used for Unreal."""
import os
from pathlib import Path
import subprocess


def build_guard(stage):
    finder = Path(os.environ['ProgramFiles(x86)']) / 'Microsoft Visual Studio/Installer/vswhere.exe'
    vs = subprocess.check_output([
        finder, '-latest', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64',
        '-property', 'installationPath', '-utf8'
    ], encoding='utf-8-sig').strip()
    if not vs:
        raise RuntimeError('Visual Studio with x64 C++ tools is required to build the MSI.')
    env = dict(os.environ, PLANNER_VCVARS=str(Path(vs) / 'VC/Auxiliary/Build/vcvars64.bat'))
    source = Path(__file__).resolve().with_suffix('.c')
    # The build products stay outside the cabinet and the source tree.
    env['PLANNER_GUARD_SOURCE'] = str(source)
    subprocess.run(
        'cmd.exe /d /c call "%PLANNER_VCVARS%" >nul && cl.exe /nologo /W4 /WX /O2 /MT /LD '
        '"%PLANNER_GUARD_SOURCE%" msi.lib /link /MACHINE:X64 /OUT:UpgradeGuard.dll',
        executable=os.environ['COMSPEC'], env=env, cwd=stage, check=True)
    return stage / 'UpgradeGuard.dll'
