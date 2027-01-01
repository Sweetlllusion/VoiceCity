<#
.SYNOPSIS
    Moves a Vice Versa or SpeechWatch install to the new name, Voice City: the files in the mods folder, and the plugin.

.DESCRIPTION
    The mod used to be called Vice Versa, and SpeechWatch before that. The new plugin does the file part itself the first
    time it loads (ViceVersa.llm.ini becomes VoiceCity.llm.ini, and so on, when the new name is free), so this script is
    only needed to do it before the game starts, to retire the old plugin, or to see what would happen (-DryRun).

    What it does, in the mods folder:
      - refuses to run while the game is running (files in use);
      - renames every ViceVersa.<anything> and SpeechWatch.<anything> file or folder to VoiceCity.<anything> unless that name
        already exists (then the old one stays, and is listed); where both old names have a file, ViceVersa's is taken;
      - renames an old plugin, ViceVersa.asi or SpeechWatch.asi, to <name>.before-voicecity (so it no longer loads);
      - with -Plugin <path to VoiceCity.asi>, copies the new plugin in.

    It deletes nothing. Everything it moves keeps its content.

.PARAMETER ModsDir
    The mods folder (default: the one in voice-city.config.json, or the first of larp, victory, darner).

.PARAMETER Plugin
    A built VoiceCity.asi to copy into the mods folder (a copy that is there already is kept as VoiceCity.asi.bak).

.PARAMETER DryRun
    Only print what would be moved.
#>
[CmdletBinding()]
param(
    [string] $ModsDir,
    [string] $Plugin,
    [switch] $DryRun
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$config = Get-VoiceCityConfig
if (-not $ModsDir) { $ModsDir = Get-ModsDir $config }
if (-not (Test-Path -LiteralPath $ModsDir)) { throw "no mods folder at $ModsDir" }

$names = @('game_scarlett_master')
if ($config.PSObject.Properties['gameProcesses'] -and @($config.gameProcesses).Count -gt 0) {
    $names = @($config.gameProcesses | ForEach-Object { ([string] $_) -replace '\.exe$', '' })
}
$running = @(Get-Process -Name $names -ErrorAction SilentlyContinue)
if ($running.Count -gt 0 -and -not $DryRun) { throw "the game is running (pid $($running[0].Id)): close it first, the files are in use" }

Write-Host "mods folder: $ModsDir"
$moved = 0
$kept = 0
foreach ($oldName in 'ViceVersa', 'SpeechWatch') {   # the newer name first
    foreach ($item in Get-ChildItem -LiteralPath $ModsDir -Force | Where-Object { $_.Name -like "$oldName.*" }) {
        if ($item.Name -like '*.asi*') { continue }   # an old plugin and its backups: handled below, never renamed to the new name
        if ($item.Name -like '*.tmp') { continue }
        $new = 'VoiceCity' + $item.Name.Substring($oldName.Length)
        $target = Join-Path $ModsDir $new
        if (Test-Path -LiteralPath $target) {
            Write-Host "  kept     $($item.Name)  ($new exists already)" -ForegroundColor Yellow
            $kept++
            continue
        }
        Write-Host "  $(if ($DryRun) { 'would move' } else { 'moved   ' })  $($item.Name)  ->  $new"
        if (-not $DryRun) { Move-Item -LiteralPath $item.FullName -Destination $target }
        $moved++
    }

    $oldPlugin = Join-Path $ModsDir "$oldName.asi"
    if (Test-Path -LiteralPath $oldPlugin) {
        $backup = "$oldPlugin.before-voicecity"
        if (Test-Path -LiteralPath $backup) { $backup = "$oldPlugin.before-voicecity.$(Get-Date -Format yyyyMMddHHmmss)" }
        Write-Host "  $(if ($DryRun) { 'would move' } else { 'moved   ' })  $oldName.asi  ->  $(Split-Path -Leaf $backup)  (the old plugin stops loading)"
        if (-not $DryRun) { Move-Item -LiteralPath $oldPlugin -Destination $backup }
    }
}

if ($Plugin) {
    if (-not (Test-Path -LiteralPath $Plugin)) { throw "no plugin at $Plugin" }
    $dest = Join-Path $ModsDir 'VoiceCity.asi'
    if (Test-Path -LiteralPath $dest) {
        Write-Host '  the current VoiceCity.asi is kept as VoiceCity.asi.bak'
        if (-not $DryRun) { Copy-Item -LiteralPath $dest "$dest.bak" -Force }
    }
    Write-Host "  $(if ($DryRun) { 'would copy' } else { 'copied   ' })  $Plugin  ->  VoiceCity.asi"
    if (-not $DryRun) { Copy-Item -LiteralPath $Plugin $dest -Force }
} elseif (-not (Test-Path -LiteralPath (Join-Path $ModsDir 'VoiceCity.asi'))) {
    Write-Host '  note: there is no VoiceCity.asi in the mods folder yet: build it (docs/building.md) and copy it beside ViceHook.dll, or run this again with -Plugin <path>.' -ForegroundColor Yellow
}

Write-Host "done: $moved moved, $kept kept$(if ($DryRun) { ' (dry run: nothing was changed)' })"
