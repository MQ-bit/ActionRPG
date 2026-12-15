# AI cost vs enemy count (Docs/perf-log/2026-12-08-ai-scaling.md). Runs the packaged game on L_Stealth (3 enemies) and the
# L_StealthPerf_30/60 copies with Unreal Insights tracing, then exports game-thread timer statistics for a fixed window.
# Needs Tools/Package/package_win64.ps1 first. The player stands at the start in the alley; the enemies patrol unaware.
param(
    [string]$Engine = "",
    [double]$From = 10, [double]$To = 35
)
$ErrorActionPreference = "Stop"
if (-not $Engine) { . "$PSScriptRoot\..\engine_root.ps1"; $Engine = Get-ProjectEngineRoot }
$root = Resolve-Path "$PSScriptRoot\..\.."
$game = Join-Path $root "Saved\Package\Windows\ActionRoguelike.exe"
$out = Join-Path $root "Saved\Perf"
New-Item -ItemType Directory -Force $out | Out-Null
$insights = "$Engine\Engine\Binaries\Win64\UnrealInsights.exe"
$runs = [ordered]@{ "03" = "/Game/Maps/L_Stealth"; "30" = "/Game/Maps/Perf/L_StealthPerf_30"; "60" = "/Game/Maps/Perf/L_StealthPerf_60" }

foreach ($n in $runs.Keys) {
    $trace = Join-Path $out "ai_$n.utrace"
    Remove-Item $trace -ErrorAction SilentlyContinue
    # -seconds ends the run (and closes the trace) after about 45 s; much longer traces outgrow what Insights loads in 32 GB.
    $p = Start-Process $game -PassThru -ArgumentList @($runs[$n], "-windowed", "-ResX=1280", "-ResY=720", "-seconds=45",
        "-trace=cpu,frame,bookmark", "-statnamedevents", "-tracefile=`"$trace`"", "-ExecCmds=`"r.VSync 0,t.MaxFPS 0`"")
    if (-not $p.WaitForExit(600000)) { Stop-Process -Id $p.Id; Write-Host "$n enemies: game did not exit"; exit 1 }

    $csv = Join-Path $out "ai_${n}_gamethread.csv"
    # No quotes inside: the whole command is already one quoted argument (the paths here have no spaces).
    $cmd = "TimingInsights.ExportTimerStatistics $csv -threads=GameThread -startTime=$From -endTime=$To"
    $i = Start-Process $insights -PassThru -ArgumentList @("-OpenTraceFile=`"$trace`"", "-AutoQuit", "-NoUI",
        "-ExecOnAnalysisCompleteCmd=`"$cmd`"", "-ABSLOG=`"$out\insights_$n.log`"")
    if (-not $i.WaitForExit(600000)) { Stop-Process -Id $i.Id; Write-Host "$n enemies: Insights export timed out"; exit 1 }
    Write-Host "$n enemies: $csv"
}
