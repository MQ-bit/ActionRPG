param([string]$Stage)

$ErrorActionPreference = "Stop"
$priorStage = $env:GASP_MANNY_STAGE
$priorDir = $env:GASP_MANNY_DIR
try {
    if ($Stage -cnotin @("collect", "retarget", "remap", "refs", "attach", "mirror", "ik", "verify", "wire", "unwire")) {
        throw "Expected collect, retarget, remap, refs, attach, mirror, ik, verify, wire or unwire"
    }
    . "$PSScriptRoot\..\..\engine_root.ps1"
    $root = (Resolve-Path "$PSScriptRoot\..\..\..").Path
    $project = Join-Path $root "ActionRoguelike.uproject"
    $editor = Join-Path (Get-ProjectEngineRoot) "Engine\Binaries\Win64\UnrealEditor.exe"
    $scriptPath = Join-Path $PSScriptRoot "stage.py"
    $env:GASP_MANNY_DIR = Join-Path $root "Saved\GaspManny"
    $runs = @($Stage)
    if ($Stage -in @("wire", "unwire")) { $runs += "read-$Stage" }
    foreach ($name in $runs) {
        if (Get-Process -Name UnrealEditor, UnrealEditor-Cmd -ErrorAction SilentlyContinue) {
            throw "Close UnrealEditor first"
        }
        [void][IO.Directory]::CreateDirectory($env:GASP_MANNY_DIR)
        $env:GASP_MANNY_STAGE = $name
        $log = Join-Path $env:GASP_MANNY_DIR "$name-$(Get-Date -Format yyyyMMdd-HHmmss-fff)-$PID.log"
        Write-Host $log
        $arguments = @("`"$project`"", "/Game/Maps/L_Test", "-RenderOffScreen", "-unattended", "-nosplash",
            "-ExecCmds=`"py $scriptPath`"", "-ABSLOG=`"$log`"")
        $process = Start-Process -FilePath $editor -ArgumentList $arguments -PassThru -WindowStyle Hidden
        if (-not $process.WaitForExit(1200000)) {
            $process.Kill()
            throw "Editor timeout in $name"
        }
        $lines = Select-String -LiteralPath $log -SimpleMatch "[Manny]"
        $lines | ForEach-Object { Write-Host $_.Line }
        if ($lines.Line -match "\[Manny\] FAIL $name\s*$") { exit 1 }
        if ($process.ExitCode -ne 0 -or -not ($lines.Line -match "\[Manny\] PASS $name\s*$")) {
            throw "No successful editor exit and summary for $name"
        }
    }
    exit 0
} catch {
    Write-Warning $_.Exception.Message
    exit 2
} finally {
    $env:GASP_MANNY_STAGE = $priorStage
    $env:GASP_MANNY_DIR = $priorDir
}
