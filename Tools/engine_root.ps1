# Dot-source to get Get-ProjectEngineRoot: the engine folder of the project's EngineAssociation, from the launcher registry,
# so the tool scripts follow an engine upgrade without a hard-coded path.
function Get-ProjectEngineRoot {
    $project = Join-Path (Resolve-Path "$PSScriptRoot\..") "ActionRoguelike.uproject"
    $version = (Get-Content $project -Raw | ConvertFrom-Json).EngineAssociation
    $builds = Get-ItemProperty "HKCU:\Software\Epic Games\Unreal Engine\Builds" -ErrorAction SilentlyContinue
    if ($builds -and $builds.$version) { return $builds.$version }
    $installed = Get-ItemProperty "HKLM:\SOFTWARE\EpicGames\Unreal Engine\$version" -ErrorAction SilentlyContinue
    if ($installed -and $installed.InstalledDirectory) { return $installed.InstalledDirectory }
    throw "Unreal Engine $version (EngineAssociation of $project) is not installed"
}
