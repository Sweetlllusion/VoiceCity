<#
.SYNOPSIS
    Moves a SpeechWatch install to the new name, Vice Versa: the files in the mods folder, and the plugin.

.DESCRIPTION
    The mod used to be called SpeechWatch. The new plugin does the file part itself the first time it loads
    (SpeechWatch.llm.ini becomes ViceVersa.llm.ini, and so on, when the new name is free), so this script is
    only needed to do it before the game starts, or to see what would happen (-DryRun).

    What it does, in the mods folder:
      - refuses to run while the game is running (files in use);
      - renames every SpeechWatch.<anything> file or folder to ViceVersa.<anything> unless that name already exists
        (then the old one stays, and is listed);
      - renames the old plugin SpeechWatch.asi to SpeechWatch.asi.before-viceversa (so it no longer loads: two
        copies of the mod in one game would fight over the same hooks);
      - with -Plugin <path to ViceVersa.asi>, copies the new plugin in.

    It deletes nothing. Everything it moves keeps its content.

.PARAMETER ModsDir
    The mods folder (default: the one in vice-versa.config.json, or the first of larp, victory, darner).

.PARAMETER Plugin
    A built ViceVersa.asi to copy into the mods folder (a copy that is there already is kept as ViceVersa.asi.bak).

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
$config = Get-ViceVersaConfig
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
foreach ($item in Get-ChildItem -LiteralPath $ModsDir -Force | Where-Object { $_.Name -like 'SpeechWatch.*' }) {
    if ($item.Name -like '*.asi*') { continue }   # the old plugin and its backups: handled below, never renamed to the new name
    if ($item.Name -like '*.tmp') { continue }
    $new = 'ViceVersa' + $item.Name.Substring('SpeechWatch'.Length)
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

$oldPlugin = Join-Path $ModsDir 'SpeechWatch.asi'
if (Test-Path -LiteralPath $oldPlugin) {
    $backup = "$oldPlugin.before-viceversa"
    if (Test-Path -LiteralPath $backup) { $backup = "$oldPlugin.before-viceversa.$(Get-Date -Format yyyyMMddHHmmss)" }
    Write-Host "  $(if ($DryRun) { 'would move' } else { 'moved   ' })  SpeechWatch.asi  ->  $(Split-Path -Leaf $backup)  (the old plugin stops loading)"
    if (-not $DryRun) { Move-Item -LiteralPath $oldPlugin -Destination $backup }
}

if ($Plugin) {
    if (-not (Test-Path -LiteralPath $Plugin)) { throw "no plugin at $Plugin" }
    $dest = Join-Path $ModsDir 'ViceVersa.asi'
    if (Test-Path -LiteralPath $dest) {
        Write-Host '  the current ViceVersa.asi is kept as ViceVersa.asi.bak'
        if (-not $DryRun) { Copy-Item -LiteralPath $dest "$dest.bak" -Force }
    }
    Write-Host "  $(if ($DryRun) { 'would copy' } else { 'copied   ' })  $Plugin  ->  ViceVersa.asi"
    if (-not $DryRun) { Copy-Item -LiteralPath $Plugin $dest -Force }
} elseif (-not (Test-Path -LiteralPath (Join-Path $ModsDir 'ViceVersa.asi'))) {
    Write-Host '  note: there is no ViceVersa.asi in the mods folder yet: build it (docs/building.md) and copy it beside ViceHook.dll, or run this again with -Plugin <path>.' -ForegroundColor Yellow
}

Write-Host "done: $moved moved, $kept kept$(if ($DryRun) { ' (dry run: nothing was changed)' })"
