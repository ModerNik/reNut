# Builds one commit in a checkout of its own (..\reNut-pack) and zips it with the game's files,
# without saves, into ..\reNut-packs. The zip holds the copyrighted game: never upload it.
# Needs this PC's build setup in out\ (dev.ps1, sdk12, venv, update) and the game in assets\.
#   .\tools\pack.ps1               # the latest commit
#   .\tools\pack.ps1 -Ref v1.2.0   # a tag, branch or commit
param([string]$Ref = 'HEAD')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$work = "$root-pack"
$packs = "$root-packs"
$build = "$work\out\build\win-amd64-release"

function Assert-Exit([string]$what) { if ($LASTEXITCODE) { throw "$what failed (exit $LASTEXITCODE)" } }

$commit = git -C $root rev-parse --verify "$Ref^{commit}"
Assert-Exit "Finding $Ref"
$name = if (git -C $root tag -l $Ref) { $Ref } else { $commit.Substring(0, 7) }
$zip = "$packs\reNut-$name.zip"
if (Test-Path -LiteralPath $zip) { throw "$zip already exists" }

# One pack at a time: they share the checkout. The builds yield to whatever else is running.
$lock = New-Object Threading.Mutex $false, 'renut-pack'
try { [void]$lock.WaitOne() } catch [Threading.AbandonedMutexException] {}
[Diagnostics.Process]::GetCurrentProcess().PriorityClass = 'BelowNormal'

if (Test-Path -LiteralPath $work) { git -C $work checkout --detach $commit }
else { git -C $root worktree add --detach $work $commit }
Assert-Exit 'Checkout'
git -C $work submodule update --init --recursive
Assert-Exit 'Submodules'
if (!(Test-Path -LiteralPath "$work\assets")) {
    New-Item -ItemType Junction -Path "$work\assets" -Target "$root\assets" | Out-Null
}

. "$root\out\dev.ps1"
Push-Location $work
try {
    # Portable CPU target. Not the dist preset: its updater installs upstream's releases over this build.
    Invoke-RenutConfigure '-DRENUT_ZEN4=OFF'
    Assert-Exit 'Configure'
    cmake --build $build --target renut
    Assert-Exit 'Build'
} finally { Pop-Location }

New-Item -ItemType Directory -Force -Path $packs | Out-Null
$crt = (Get-Item "$env:VCToolsRedistDir\x64\Microsoft.VC*.CRT").FullName
& "$root\out\venv\Scripts\python.exe" "$PSScriptRoot\pack_zip.py" $root $build $crt $zip
Assert-Exit 'Zip'
