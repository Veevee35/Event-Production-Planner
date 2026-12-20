# Assemble a verified runtime mesh pack from the versioned geometry blocks.
[CmdletBinding()]
param([string]$Destination = (Join-Path $PSScriptRoot 'ShowFixtures\Models.bin'))
$ErrorActionPreference = 'Stop'
$blocks = Join-Path $PSScriptRoot 'ShowFixtures\Geometry'
$manifest = Get-Content -Raw -LiteralPath (Join-Path $blocks 'manifest.json') | ConvertFrom-Json
if (!(($manifest.sha256 -match '^[0-9a-f]{64}$') -and $manifest.entries.Count)) { throw 'Invalid fixture manifest.' }
if (Test-Path -LiteralPath $Destination -PathType Leaf) {
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $Destination).Hash -eq $manifest.sha256) { return }
}
$part = "$Destination.$([guid]::NewGuid().ToString('N')).partial"
try {
    $output = [IO.File]::Open($part, [IO.FileMode]::CreateNew)
    try {
        foreach ($entry in $manifest.entries) {
            if ($entry.file -notmatch '^\d{4}\.gz$') { throw 'Unexpected fixture block name.' }
            $file = Join-Path $blocks $entry.file
            if ((Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash -ne $entry.sha256) {
                throw "Damaged fixture geometry in $file"
            }
            $inputStream = [IO.File]::OpenRead($file)
            try {
                $gzip = [IO.Compression.GZipStream]::new($inputStream, [IO.Compression.CompressionMode]::Decompress)
                try { $gzip.CopyTo($output) } finally { $gzip.Dispose() }
            } finally { $inputStream.Dispose() }
        }
    } finally { $output.Dispose() }
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $part).Hash -ne $manifest.sha256) { throw 'Fixture hash mismatch.' }
    if (Test-Path -LiteralPath $Destination) {
        $backup = "$Destination.$([guid]::NewGuid().ToString('N')).bak"
        [IO.File]::Replace($part, $Destination, $backup)
        Write-Host "Previous geometry preserved in $backup"
    } else {
        [IO.File]::Move($part, $Destination)
    }
    Write-Host "Verified $Destination"
} finally {
    if (Test-Path -LiteralPath $part) { Remove-Item -LiteralPath $part }
}
