$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    & "$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /platform:x64 /optimize+ /r:System.Web.Extensions.dll /r:System.Windows.Forms.dll /resource:BlenderBridge.py,BlenderBridge.py /out:TSAVSketchUp.exe TSAVSketchUp.cs Geometry.cs Gltf.cs BlenderBridge.cs
    if ($LASTEXITCODE -ne 0) { throw "TSAV model converter build failed" }
} finally {
    Pop-Location
}
