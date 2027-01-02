# Records the first-person camera in every case of view_cases.py (record_view.py) and judges it against the limits in judge_view.py.
# Exit code: 0 = all within the limits, 1 = something is over, 2 = could not run (editor open, timeout, missing records).
# -Only "jog;hang and climb" runs just those, -Film 8 saves every 8th frame as the camera sees it, -ThirdPerson records the other view and only prints its numbers.
# -Trial takes the trial player and adds its moves (bar, holds, roll). Its clips are not in the repository.
# Two editors share the work, at once when the memory allows it (about 7 GB each).
param([int]$TimeoutSeconds = 600, [string]$Only = "", [int]$Film = 0, [switch]$ThirdPerson, [switch]$Trial, [string]$GameMode = "")

$Root = Resolve-Path "$PSScriptRoot\..\.."
$Project = Join-Path $Root "ActionRoguelike.uproject"
$Out = Join-Path $Root "Saved\FirstPersonView"
. "$PSScriptRoot\..\engine_root.ps1"
$Editor = Join-Path (Get-ProjectEngineRoot) "Engine\Binaries\Win64\UnrealEditor.exe"

# Only an editor on this project locks its files; editors of other projects may stay open.
$ProjectName = Split-Path $Project -Leaf
if (Get-CimInstance Win32_Process -Filter "Name = 'UnrealEditor.exe'" | Where-Object { $_.CommandLine -like "*$ProjectName*" }) {
    Write-Output "could-not-run: close the Unreal Editor first"
    exit 2
}
$Parts = if ($Only) { 1 } else { 2 }
$AtOnce = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1MB -gt 16
$Deadline = (Get-Date).AddSeconds($TimeoutSeconds)
New-Item -ItemType Directory -Force $Out | Out-Null
$env:FPV_ONLY = $Only
$env:FPV_FILM = "$Film"
$env:FPV_THIRD = if ($ThirdPerson) { "1" } else { "" }
$env:FPV_TRIAL = if ($Trial) { "1" } else { "" }
$env:MREG_GAMEMODE = if ($Trial -and -not $GameMode) { "/Game/Parkour/HoldWall/BP_GameMode_HoldWall.BP_GameMode_HoldWall_C" } else { $GameMode }
$Cheap = if ($Film) { @() } else { "-dpcvars=r.DynamicGlobalIlluminationMethod=0,r.ReflectionMethod=0,r.Shadow.Virtual.Enable=0,r.ScreenPercentage=50" }
$Runs = foreach ($Part in 0..($Parts - 1)) {
    $Name = Join-Path $Out "part$Part"
    Remove-Item "$Name.json", "$Name.log" -ErrorAction SilentlyContinue
    if ($Film) { New-Item -ItemType Directory -Force "${Name}_film" | Out-Null }
    $env:FPV_OUT = $Name
    $env:FPV_PART = "$Part/$Parts"
    $Arguments = @("`"$Project`"", "/Game/Maps/L_Parkour", "-RenderOffScreen", "-ResX=640", "-ResY=360", "-nosound", "-unattended", "-nosplash", "-benchmark", "-fps=60",
        "-ExecCmds=`"py $PSScriptRoot\record_view.py`"", "-ABSLOG=`"$Name.log`"") + $Cheap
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
    $Summary = Select-String -Path "$($Run.Name).log" -Pattern "\[FPV\] (.*)" | Select-Object -Last 1
    if (-not $Summary -or $Summary.Line -notmatch "SUMMARY recorded (\d+) of \1$") {
        Write-Output "could-not-run: $($Summary.Line) (log: $($Run.Name).log)"
        $Failed = $true
    }
}
if ($Failed) { exit 2 }
# Typed: a single string would be splatted letter by letter.
[string[]]$Arguments = $Runs | ForEach-Object { "$($_.Name).json" }
if ($ThirdPerson) { $Arguments += "--report" }
python "$PSScriptRoot\judge_view.py" @Arguments
exit $LASTEXITCODE
