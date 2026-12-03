# Checks every mocap AnimSequence in a content folder in a headless commandlet (read-only) and prints the result.
# Exit code: 0 = all clips pass, 1 = a clip failed, 2 = could not run (timeout, no summary, no clips).
param([string]$Folder = "/Game/RGBMoCap_Test", [switch]$InPlace, [int]$TimeoutSeconds = 600)

$Root = Resolve-Path "$PSScriptRoot\..\.."
$Project = Join-Path $Root "ActionRoguelike.uproject"
$Script = Join-Path $PSScriptRoot "mocap_check.py"
$Log = Join-Path $Root "Saved\Logs\MocapCheck.log"
$Editor = "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"

$env:MOCAP_CHECK_DIR = $Folder
$env:MOCAP_CHECK_INPLACE = if ($InPlace) { "1" } else { "0" }
Remove-Item $Log -ErrorAction SilentlyContinue
$proc = Start-Process -FilePath $Editor -ArgumentList "`"$Project`"", "-run=pythonscript", "-script=`"$Script`"", "-unattended", "-nullrhi", "-nosplash",
    "-ABSLOG=`"$Log`"" -PassThru -WindowStyle Hidden
if (-not $proc.WaitForExit($TimeoutSeconds * 1000)) {
    $proc.Kill()
    Write-Output "could-not-run: timed out after $TimeoutSeconds s (log: $Log)"
    exit 2
}
$lines = Select-String -Path $Log -Pattern "\[MOCAP\] (CASE|SUMMARY)" | ForEach-Object { $_.Line -replace '^.*\[MOCAP\] ', '' }
$lines | ForEach-Object { Write-Output $_ }
$summary = $lines | Where-Object { $_ -like "SUMMARY*" } | Select-Object -Last 1
if (-not $summary -or $summary -like "*could-not-run*") { exit 2 }
if ($summary -match "fail 0 ") { exit 0 }
exit 1
