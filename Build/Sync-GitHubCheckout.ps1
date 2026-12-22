# Refresh an existing GitHub Desktop checkout without discarding local work.
[CmdletBinding()]
param(
    [string]$Checkout,
    [ValidatePattern('^[0-9a-fA-F]{7,40}$')][string]$ExpectedCommit
)
$ErrorActionPreference = 'Stop'
if ($env:GIT_DIR -or $env:GIT_WORK_TREE -or $env:GIT_INDEX_FILE) {
    throw 'Run this script from a shell without Git directory, worktree or index overrides.'
}
if (!$Checkout) {
    $Checkout = Join-Path $env:USERPROFILE 'Documents\GitHub\Event-Production-Planner'
    if (!(Test-Path -LiteralPath (Join-Path $Checkout '.git'))) {
        $Checkout = Join-Path $env:USERPROFILE 'Documents\GitHub\TSAVPreVisTool'
    }
}
if (!(Test-Path -LiteralPath (Join-Path $Checkout '.git'))) {
    throw "No Git checkout at $Checkout. Select your Event Production Planner checkout with -Checkout."
}
$Checkout = (Resolve-Path -LiteralPath $Checkout).ProviderPath

function Invoke-CheckoutGit {
    $Output = & git -C $Checkout @args
    if ($LASTEXITCODE -ne 0) { throw "git $args failed in $Checkout (exit $LASTEXITCODE)." }
    $Output
}

function Assert-CleanCheckout {
    $Changes = @(Invoke-CheckoutGit status --porcelain=v1 --untracked-files=all)
    if ($Changes.Count) {
        throw "Local changes in $Checkout. Save or move these files before syncing:$([Environment]::NewLine)$($Changes -join [Environment]::NewLine)"
    }
}

if ((Invoke-CheckoutGit branch --show-current) -cne 'main') { throw "Switch $Checkout to the main branch before syncing." }
$Remote = Invoke-CheckoutGit remote get-url origin
$CurrentRemote = 'https://github.com/Veevee35/Event-Production-Planner.git'
if ($Remote -notmatch '^https://github\.com/Veevee35/(?:Event-Production-Planner|TSAVPreVisTool)(?:\.git)?/?$') {
    throw "Expected origin to point to $CurrentRemote."
}
Invoke-CheckoutGit lfs version
$Before = Invoke-CheckoutGit rev-parse HEAD
$Empty = !(Get-ChildItem -Force -LiteralPath $Checkout | Where-Object Name -ne '.git' | Select-Object -First 1)
if ($Empty) {
    $Staged = @(Invoke-CheckoutGit diff --cached --name-only HEAD --)
    if ($Staged.Count) { throw "Empty worktree has an incomplete index or staged edits. First changed path: $($Staged[0])" }
} else {
    Assert-CleanCheckout
}

if ($Remote -match '/TSAVPreVisTool(?:\.git)?/?$') {
    Invoke-CheckoutGit remote set-url origin $CurrentRemote
}
Invoke-CheckoutGit fetch --no-tags origin refs/heads/main:refs/remotes/origin/main
$Target = Invoke-CheckoutGit rev-parse refs/remotes/origin/main
if ($ExpectedCommit -and $Target -notlike "$ExpectedCommit*") {
    throw "Expected origin/main at $ExpectedCommit, found $Target."
}
if ((Invoke-CheckoutGit merge-base $Before $Target) -ne $Before) {
    throw "Cannot fast-forward local main ($Before) to origin/main ($Target). Local commits are preserved."
}

# Restore only missing files in an interrupted initial checkout. Defer LFS
# hydration until after the fast-forward so only current assets are fetched.
$PreviousSmudge = $env:GIT_LFS_SKIP_SMUDGE
try {
    $env:GIT_LFS_SKIP_SMUDGE = '1'
    if ($Empty) {
        Write-Host "Restoring missing tracked files in $Checkout"
        Invoke-CheckoutGit checkout-index --all
        Assert-CleanCheckout
    }
    Invoke-CheckoutGit merge --ff-only --no-autostash --no-overwrite-ignore --no-stat $Target
} finally {
    $env:GIT_LFS_SKIP_SMUDGE = $PreviousSmudge
}
Invoke-CheckoutGit lfs pull origin
$Pointer = Invoke-CheckoutGit lfs ls-files | Where-Object { $_ -match '^[0-9a-f]+ - ' } | Select-Object -First 1
if ($Pointer) { throw "Git LFS content is missing. First unresolved pointer: $Pointer" }

$Restore = Join-Path $Checkout 'Build\Restore-FixtureModels.ps1'
if (Test-Path -LiteralPath $Restore -PathType Leaf) {
    & $Restore
    $Pack = Join-Path $Checkout 'Build\ShowFixtures'
    $Manifest = Get-Content -LiteralPath (Join-Path $Pack 'Geometry\manifest.json') -Raw | ConvertFrom-Json
    $Hash = (Get-FileHash -LiteralPath (Join-Path $Pack 'Models.bin') -Algorithm SHA256).Hash
    if ($Hash -ne $Manifest.sha256) { throw "Fixture model SHA-256 mismatch in $Pack." }
}
if ((Invoke-CheckoutGit rev-parse HEAD) -ne $Target -or (Invoke-CheckoutGit rev-parse refs/remotes/origin/main) -ne $Target) {
    throw "Checkout verification failed. HEAD and origin/main must both match $Target."
}
# Keep verified installers next to the checkout for release uploads, outside Git.
$VersionFile = Join-Path $Checkout 'Build\Installer\version.txt'
if (Test-Path -LiteralPath $VersionFile) {
    $Version = (Get-Content -Raw -LiteralPath $VersionFile).Trim()
    if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw 'Invalid checkout version.' }
    $File = "Event-Production-Planner-$Version-Win64.msi"
    $Repo = Split-Path -Parent $PSScriptRoot
    $Folder = Join-Path $Checkout "Release\$Version"
    foreach ($Source in @("$Repo\Release\$Version", "$Repo\Saved\WindowsRelease\Release\$Version")) {
        if (!(Test-Path -LiteralPath "$Source\$File.sha256")) { continue }
        $Hash = ((Get-Content -Raw -LiteralPath "$Source\$File.sha256").Trim() -split '\s+')[0]
        if ($Hash -notmatch '^[a-fA-F0-9]{64}$' -or (Get-FileHash -LiteralPath "$Source\$File").Hash -ne $Hash) {
            throw "Release checksum failed for $File."
        }
        $Notes = Join-Path $Checkout "Releases\v$Version.md"
        if (!(Test-Path -LiteralPath $Notes) -or !(Select-String -Quiet -SimpleMatch -LiteralPath $Notes -Pattern $Hash)) {
            throw 'The installer checksum does not match the release notes for this checkout.'
        }
        New-Item -ItemType Directory -Path $Folder -Force | Out-Null
        foreach ($Leaf in $File, "$File.sha256") {
            if (!(Test-Path -LiteralPath "$Folder\$Leaf")) {
                [IO.File]::Copy("$Source\$Leaf","$Folder\$Leaf",$false)
            }
            if ((Get-FileHash -LiteralPath "$Folder\$Leaf").Hash -ne (Get-FileHash -LiteralPath "$Source\$Leaf").Hash) {
                throw "Existing $Folder\$Leaf differs. No file was replaced."
            }
        }
        Write-Host "Upload the verified installer and checksum from $Folder"
        break
    }
}
Assert-CleanCheckout
Write-Host "Verified clean GitHub checkout at $Target in $Checkout"
