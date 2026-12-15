# Builds, cooks and stages a Win64 game build into Saved/Package (gitignored). Close the editor first.
# Exit codes: 0 built, 1 failed (see the log path printed at the end).
param(
    [ValidateSet("Development", "Shipping")] [string]$Config = "Development",
    [string]$Engine = ""
)
$ErrorActionPreference = "Stop"
if (-not $Engine) { . "$PSScriptRoot\..\engine_root.ps1"; $Engine = Get-ProjectEngineRoot }
$root = Resolve-Path "$PSScriptRoot\..\.."
$project = Join-Path $root "ActionRoguelike.uproject"
$out = Join-Path $root "Saved\Package"
$log = Join-Path $root "Saved\Logs\package_win64.log"

if (Get-Process UnrealEditor -ErrorAction SilentlyContinue) {
    Write-Host "Close the Unreal Editor first (the cook needs the content unlocked)."
    exit 1
}

# -NoUBA: UBA's default port falls in a TCP range Windows reserves on this machine (Docs/Gotchas.md).
& "$Engine\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun `
    "-project=$project" -platform=Win64 "-clientconfig=$Config" `
    -build -cook -stage -pak -archive "-archivedirectory=$out" `
    -noP4 -utf8output -unattended "-ubtargs=-NoUBA" *> $log

$code = $LASTEXITCODE
$exe = Get-ChildItem $out -Recurse -Filter "ActionRoguelike*.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
if ($code -eq 0 -and $exe) {
    Write-Host "Built: $($exe.FullName)"
    exit 0
}
Write-Host "Package failed (RunUAT exit $code). Log: $log"
Select-String $log -Pattern "Error:|error [A-Z]+\d+|BUILD FAILED" | Select-Object -Last 15 | ForEach-Object { $_.Line }
exit 1
