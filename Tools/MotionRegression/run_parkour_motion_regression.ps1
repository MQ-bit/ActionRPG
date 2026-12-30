# Runs the parkour motion regression test in a headless editor and prints the result.
# Exit code: 0 = all cases pass, 1 = a case failed, 2 = could not run (editor open, timeout, no summary).
# The game advances 1/60 s per frame whatever the machine manages, so another program on the GPU cannot fail a case.
# -Cvars "ar.Parkour.MatchFeet 0" sets console variables before the cases run (separate several with ;).
# -Shapes runs the shape test for the jump key instead (traversal_shapes.py).
param([int]$TimeoutSeconds = 600, [string]$Cvars = "", [switch]$Shapes)
$env:MREG_CVARS = $Cvars

$Root = Resolve-Path "$PSScriptRoot\..\.."
$Project = Join-Path $Root "ActionRoguelike.uproject"
$Script = Join-Path $PSScriptRoot $(if ($Shapes) { "traversal_shapes.py" } else { "parkour_motion_regression.py" })
$Log = Join-Path $Root $(if ($Shapes) { "Saved\Logs\TraversalShapes.log" } else { "Saved\Logs\MotionRegression.log" })
. "$PSScriptRoot\..\engine_root.ps1"
$Editor = Join-Path (Get-ProjectEngineRoot) "Engine\Binaries\Win64\UnrealEditor.exe"

# Only an editor on this project locks its files; editors of other projects may stay open.
$ProjectName = Split-Path $Project -Leaf
if (Get-CimInstance Win32_Process -Filter "Name = 'UnrealEditor.exe'" | Where-Object { $_.CommandLine -like "*$ProjectName*" }) {
    Write-Output "could-not-run: close the Unreal Editor first"
    exit 2
}
Remove-Item $Log -ErrorAction SilentlyContinue
$proc = Start-Process -FilePath $Editor -ArgumentList "`"$Project`"", "/Game/Maps/L_Parkour", "-RenderOffScreen", "-unattended", "-nosplash", "-benchmark", "-fps=60",
    "-ExecCmds=`"py $Script`"", "-ABSLOG=`"$Log`"" -PassThru -WindowStyle Hidden
if (-not $proc.WaitForExit($TimeoutSeconds * 1000)) {
    $proc.Kill()
    Write-Output "could-not-run: timed out after $TimeoutSeconds s (log: $Log)"
    exit 2
}
$lines = Select-String -Path $Log -Pattern "\[MREG\] (CASE|SUMMARY|cvar)" | ForEach-Object { $_.Line -replace '^.*\[MREG\] ', '' }
$lines | ForEach-Object { Write-Output $_ }
$summary = $lines | Where-Object { $_ -like "SUMMARY*" } | Select-Object -Last 1
if (-not $summary -or $summary -like "*could-not-run*") { exit 2 }
if ($summary -match "fail 0 ") { exit 0 }
exit 1
