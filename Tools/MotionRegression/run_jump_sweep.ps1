# Runs the jump sweep (jump_sweep.py) in headless editors and judges the records against jump_sweep_known.txt.
# Exit code: 0 = nothing new looks wrong, 1 = something new, 2 = could not run (editor open, timeout, no summary).
# Two editors share the work, at once when the memory allows it (about 7 GB each): 4 minutes instead of 7.
# -Only "wall h90 jog 100;gap h120 gap200 sprint 100" runs just those, -Film saves pictures of them, -Write makes the records the accepted list.
param([int]$TimeoutSeconds = 1200, [string]$Only = "", [switch]$Film, [switch]$Write)

$Root = Resolve-Path "$PSScriptRoot\..\.."
$Project = Join-Path $Root "ActionRoguelike.uproject"
$Out = Join-Path $Root "Saved\JumpSweep"
. "$PSScriptRoot\..\engine_root.ps1"
$Editor = Join-Path (Get-ProjectEngineRoot) "Engine\Binaries\Win64\UnrealEditor.exe"

# Only an editor on this project locks its files; editors of other projects may stay open.
$ProjectName = Split-Path $Project -Leaf
if (Get-CimInstance Win32_Process -Filter "Name = 'UnrealEditor.exe'" | Where-Object { $_.CommandLine -like "*$ProjectName*" }) {
    Write-Output "could-not-run: close the Unreal Editor first"
    exit 2
}
if ($Write -and $Only) {
    Write-Output "could-not-run: -Write needs all situations, not -Only"
    exit 2
}
# Always the same two halves: the pose left from one jump shows in the first frames of the next, so the order must not depend on the memory.
$Parts = if ($Only) { 1 } else { 2 }
$AtOnce = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1MB -gt 16
$Deadline = (Get-Date).AddSeconds($TimeoutSeconds)
New-Item -ItemType Directory -Force $Out | Out-Null
$env:SWEEP_ONLY = $Only
$env:SWEEP_FILM = if ($Film) { "1" } else { "" }
$Cheap = if ($Film) { @() } else { "-dpcvars=r.DynamicGlobalIlluminationMethod=0,r.ReflectionMethod=0,r.Shadow.Virtual.Enable=0,r.ScreenPercentage=50" }
$Runs = foreach ($Part in 0..($Parts - 1)) {
    $Name = Join-Path $Out "part$Part"
    Remove-Item "$Name.json", "$Name.log" -ErrorAction SilentlyContinue
    if ($Film) { New-Item -ItemType Directory -Force "${Name}_film" | Out-Null }
    $env:SWEEP_OUT = $Name
    $env:SWEEP_PART = "$Part/$Parts"
    $Arguments = @("`"$Project`"", "/Game/Maps/L_Parkour", "-RenderOffScreen", "-ResX=640", "-ResY=360", "-nosound", "-unattended", "-nosplash", "-benchmark", "-fps=60",
        "-ExecCmds=`"py $PSScriptRoot\jump_sweep.py`"", "-ABSLOG=`"$Name.log`"") + $Cheap
    $Process = Start-Process -FilePath $Editor -ArgumentList $Arguments -PassThru -WindowStyle Hidden
    if (-not $AtOnce) { [void]$Process.WaitForExit([int][Math]::Max(1, ($Deadline - (Get-Date)).TotalMilliseconds)) }
    @{ Name = $Name; Process = $Process }
}
$Failed = $false
foreach ($Run in $Runs) {
    if (-not $Run.Process.WaitForExit([int][Math]::Max(1, ($Deadline - (Get-Date)).TotalMilliseconds))) {
        $Run.Process.Kill()
        Write-Output "could-not-run: timed out after $TimeoutSeconds s (log: $($Run.Name).log)"
        $Failed = $true
        continue
    }
    $Summary = Select-String -Path "$($Run.Name).log" -Pattern "\[SWEEP\] (.*)" | Select-Object -Last 1
    if (-not $Summary -or $Summary.Line -notmatch "SUMMARY done (\d+) of \1$") {
        Write-Output "could-not-run: $($Summary.Line) (log: $($Run.Name).log)"
        $Failed = $true
    }
}
if ($Failed) { exit 2 }
# Typed: a single string would be splatted letter by letter.
[string[]]$Arguments = $Runs | ForEach-Object { "$($_.Name).json" }
if ($Write) { $Arguments += "--write" }
python "$PSScriptRoot\judge_jump_sweep.py" @Arguments
exit $LASTEXITCODE
