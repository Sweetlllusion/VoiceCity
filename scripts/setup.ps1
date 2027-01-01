#Requires -Version 5.1
<#
.SYNOPSIS
    First-run wizard: gets Voice City from a fresh download to an NPC that answers.

.DESCRIPTION
    Does the steps of docs/getting-started.md for you, asking before each:
      1. finds your mods folder (where ViceHook loads plugins) and saves it in voice-city.config.json;
      2. copies the plugin (VoiceCity.asi, built by docs/building.md) into it;
      3. asks which model answers the NPCs and writes its key to .env and to VoiceCity.llm.ini;
      4. runs doctor.ps1, which says what works and what is the next step.
    Nothing is sent anywhere. Every file it writes is in your mods folder or this repository (the key file .env and
    voice-city.config.json are ignored by git). Run it again at any time: it keeps what you already set.

.PARAMETER Provider
    deepseek, openai, openrouter, claude, groq, mistral, local, remote or custom. Without it you are asked.
.PARAMETER ApiKey
    The key of a hosted provider. Without it you are asked (the typing is hidden).
.PARAMETER Model
    Overrides the provider's default model.
.PARAMETER ModsDir
    The mods folder. Without it: the one in voice-city.config.json, then the first of larp, victory, darner.
.PARAMETER Plugin
    The VoiceCity.asi to install (default: plugin\build\Release\VoiceCity.asi, then VoiceCity.asi in the repository root).
.PARAMETER NonInteractive
    Never ask: use the parameters and defaults, and stop with an error when something is missing.
.PARAMETER SkipPlugin
    Do not copy the plugin (you did it yourself).
.PARAMETER Probe
    Let the doctor send one tiny request to the model to prove the key works (costs a fraction of a cent on a hosted model).
#>
[CmdletBinding()]
param(
    [ValidateSet('local', 'remote', 'deepseek', 'openai', 'openrouter', 'claude', 'groq', 'mistral', 'custom')]
    [string] $Provider,
    [string] $ApiKey,
    [string] $Model,
    [string] $ModsDir,
    [string] $Plugin,
    [switch] $NonInteractive,
    [switch] $SkipPlugin,
    [switch] $Probe
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')

function Say([string] $t, [string] $c = 'Gray') { Write-Host "  $t" -ForegroundColor $c }
function Step([string] $t) { Write-Host ''; Write-Host "== $t" -ForegroundColor Cyan }
function Ask([string] $Question, [string] $Default = '') {
    if ($NonInteractive) { return $Default }
    $suffix = ''
    if ($Default) { $suffix = " [$Default]" }
    $a = Read-Host "  $Question$suffix"
    if ([string]::IsNullOrWhiteSpace($a)) { return $Default }
    return $a.Trim()
}
function Confirm-Yes([string] $Question, [bool] $Default = $true) {
    if ($NonInteractive) { return $Default }
    $d = 'Y/n'
    if (-not $Default) { $d = 'y/N' }
    $a = Read-Host "  $Question ($d)"
    if ([string]::IsNullOrWhiteSpace($a)) { return $Default }
    return ($a.Trim().ToLower().StartsWith('y'))
}
function Ask-Secret([string] $Question) {
    if ($NonInteractive) { return '' }
    $s = Read-Host "  $Question" -AsSecureString
    $p = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($s)
    try { return [Runtime.InteropServices.Marshal]::PtrToStringBSTR($p) } finally { [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($p) }
}

Write-Host ''
Write-Host '  Voice City - first run' -ForegroundColor Cyan
Write-Host '  ----------------------' -ForegroundColor DarkCyan

# ---- 1. the mods folder --------------------------------------------------------------------------------------------------
Step '1 of 4: the mods folder'
$cfgFile = $env:VOICECITY_CONFIG
if (-not $cfgFile) { $cfgFile = Join-Path $RepoRoot 'voice-city.config.json' }
$cfg = Get-VoiceCityConfig
if (-not $ModsDir) { $ModsDir = Get-ModsDir $cfg }
$loaderThere = Test-Path -LiteralPath (Join-Path $ModsDir 'ViceHook.dll')
if (-not (Test-Path -LiteralPath $ModsDir)) {
    Say "No folder at $ModsDir." Yellow
    Say 'ViceHook (the loader) creates it when it first runs. Install it first (docs/installing.md), start the game once, then run this again.' Yellow
    Say 'You can also name the folder yourself: setup.ps1 -ModsDir "C:\path\to\mods".' Yellow
    if ($NonInteractive -or -not (Confirm-Yes "Create $ModsDir anyway?" $false)) { exit 1 }
    New-Item -ItemType Directory -Force -Path $ModsDir | Out-Null
} else {
    Say "Mods folder: $ModsDir" Green
    if (-not $loaderThere) { Say 'ViceHook.dll is not in it (it may live one folder up, next to the game launcher; docs/installing.md).' Yellow }
}
$ModsDir = (Resolve-Path -LiteralPath $ModsDir).Path
if (Confirm-Yes 'Remember this folder in voice-city.config.json?') {
    $map = [ordered]@{}
    if (Test-Path -LiteralPath $cfgFile) {
        foreach ($p in $cfg.PSObject.Properties) { $map[$p.Name] = $p.Value }
    } else {
        $map['_readme'] = 'Your own paths. Ignored by git. See voice-city.config.example.json for every field.'
    }
    $map['modsDir'] = $ModsDir
    [IO.File]::WriteAllText($cfgFile, (($map | ConvertTo-Json -Depth 8) + "`n"), (New-Object Text.UTF8Encoding($false)))
    Say "Saved to $cfgFile"
}
$env:VOICECITY_MODS = $ModsDir

# ---- 2. the plugin -------------------------------------------------------------------------------------------------------
Step '2 of 4: the plugin'
if ($SkipPlugin) {
    Say 'Skipped (-SkipPlugin).'
} else {
    if (-not $Plugin) {
        foreach ($c in (Join-Path $RepoRoot 'plugin\build\Release\VoiceCity.asi'), (Join-Path $RepoRoot 'VoiceCity.asi')) {
            if (Test-Path -LiteralPath $c) { $Plugin = $c; break }
        }
    }
    $target = Join-Path $ModsDir 'VoiceCity.asi'
    if (-not $Plugin -or -not (Test-Path -LiteralPath $Plugin)) {
        if (Test-Path -LiteralPath $target) {
            Say 'No new plugin to copy; the one in your mods folder stays.' Yellow
        } else {
            Say 'There is no VoiceCity.asi yet. Build it (docs/building.md: three commands, Visual Studio Build Tools + CMake),' Yellow
            Say 'or download a build and run: setup.ps1 -Plugin path\to\VoiceCity.asi' Yellow
            if ($NonInteractive) { exit 1 }
        }
    } elseif (Get-Process -Name 'game_scarlett_master' -ErrorAction SilentlyContinue) {
        Say 'The game is running: the plugin file is locked. Close the game and run this again.' Red
        exit 1
    } elseif (Confirm-Yes "Copy $Plugin to your mods folder?") {
        if (Test-Path -LiteralPath $target) {
            Copy-Item -LiteralPath $target "$target.before-setup" -Force
            Say 'The previous VoiceCity.asi is kept as VoiceCity.asi.before-setup.'
        }
        Copy-Item -LiteralPath $Plugin -Destination $target -Force
        Say 'Installed VoiceCity.asi.' Green
    }
    foreach ($name in 'ViceVersa', 'SpeechWatch') {
        if (Test-Path -LiteralPath (Join-Path $ModsDir "$name.asi")) {
            Say "An old $name.asi is also there: run scripts\migrate-from-old-name.ps1 to retire it." Yellow
        }
    }
}

# ---- 3. the language model -----------------------------------------------------------------------------------------------
Step '3 of 4: who answers the NPCs'
$menu = [ordered]@{
    '1' = @('deepseek',   'DeepSeek    - cheap and quick, a hosted API (a few cents an hour of play)')
    '2' = @('openai',     'OpenAI      - a hosted API')
    '3' = @('claude',     'Claude      - a hosted API')
    '4' = @('groq',       'Groq        - hosted, very fast, has a free tier')
    '5' = @('mistral',    'Mistral     - a hosted API')
    '6' = @('openrouter', 'OpenRouter  - one key, many models')
    '7' = @('local',      'Local       - llama.cpp on this PC: free and private, needs a GPU and a model file')
    '8' = @('custom',     'Another OpenAI-compatible server (LM Studio, Ollama, vLLM, ...)')
}
if (-not $Provider) {
    if ($NonInteractive) { Say 'Give -Provider in non-interactive mode.' Red; exit 1 }
    foreach ($k in $menu.Keys) { Say "$k) $($menu[$k][1])" }
    $pick = Ask 'Your choice' '1'
    if (-not $menu.Contains($pick)) { Say 'Not a choice.' Red; exit 1 }
    $Provider = $menu[$pick][0]
}
$keyVars = @{ deepseek = 'DEEPSEEK_API_KEY'; openai = 'OPENAI_API_KEY'; claude = 'ANTHROPIC_API_KEY'; groq = 'GROQ_API_KEY'; mistral = 'MISTRAL_API_KEY'; openrouter = 'OPENROUTER_API_KEY' }
$sw = @{ Provider = $Provider; NoLaunch = $true }
$dotenv = Join-Path $RepoRoot '.env'

if ($keyVars.ContainsKey($Provider)) {
    $var = $keyVars[$Provider]
    if (-not $ApiKey) { $ApiKey = [Environment]::GetEnvironmentVariable($var) }
    if (-not $ApiKey -and (Test-Path -LiteralPath $dotenv)) {
        foreach ($line in Get-Content -LiteralPath $dotenv) { if ($line -match "^\s*$var\s*=\s*(.+?)\s*$") { $ApiKey = $Matches[1].Trim('"').Trim("'") } }
    }
    if (-not $ApiKey) {
        Say "A $Provider key is needed ($var). It is stored only in .env here and in your mods folder, never anywhere else."
        $ApiKey = Ask-Secret 'Paste the key (hidden)'
    }
    if (-not $ApiKey) { Say "No key: nothing to set up. Put $var=... in .env, or pass -ApiKey." Red; exit 1 }
    # .env: replace the line of this key, keep the others.
    $lines = @()
    if (Test-Path -LiteralPath $dotenv) { $lines = @(Get-Content -LiteralPath $dotenv) }
    elseif (Test-Path -LiteralPath (Join-Path $RepoRoot '.env.example')) { $lines = @(Get-Content -LiteralPath (Join-Path $RepoRoot '.env.example')) }
    $done = $false
    $out = foreach ($l in $lines) { if ($l -match "^\s*$var\s*=") { "$var=$ApiKey"; $done = $true } else { $l } }
    if (-not $done) { $out = @($out) + "$var=$ApiKey" }
    [IO.File]::WriteAllText($dotenv, ((@($out) -join "`r`n") + "`r`n"), (New-Object Text.UTF8Encoding($false)))
    Say "Key saved in .env ($var)."
    $sw['ApiKey'] = $ApiKey
    if ($Model) { $sw['Model'] = $Model }
} elseif ($Provider -eq 'local') {
    $exe = [string] (Get-ConfigValue $cfg 'llm' 'exe' '')
    $gguf = [string] (Get-ConfigValue $cfg 'llm' 'model' '')
    if (-not $exe -or -not $gguf) {
        Say 'A local model needs two paths, saved in voice-city.config.json under "llm":'
        Say 'exe   = llama-server.exe from github.com/ggml-org/llama.cpp (a release build)'
        Say 'model = a .gguf chat model; a 7-9B instruct model at Q4 or Q5 is a good start (docs/language-models.md)'
        if ($NonInteractive) { Say 'Edit voice-city.config.json, then run this again.' Red; exit 1 }
        if (-not $exe) { $exe = Ask 'Path to llama-server.exe' '' }
        if (-not $gguf) { $gguf = Ask 'Path to the .gguf model' '' }
        if (-not (Test-Path -LiteralPath $exe) -or -not (Test-Path -LiteralPath $gguf)) { Say 'One of those paths does not exist.' Red; exit 1 }
        $map = [ordered]@{}
        $cfg2 = Get-VoiceCityConfig
        foreach ($p in $cfg2.PSObject.Properties) { $map[$p.Name] = $p.Value }
        $llm = [ordered]@{}
        if ($map.Contains('llm') -and $map['llm']) { foreach ($p in $map['llm'].PSObject.Properties) { $llm[$p.Name] = $p.Value } }
        $llm['exe'] = $exe; $llm['model'] = $gguf
        $map['llm'] = $llm
        [IO.File]::WriteAllText($cfgFile, (($map | ConvertTo-Json -Depth 8) + "`n"), (New-Object Text.UTF8Encoding($false)))
        Say 'Saved.'
    }
    Say 'The local server is started by voice-city.ps1 -Provider local (or the launcher Play tab) before each session.'
    $sw['NoServer'] = $true
} else {
    $url = [string] (Get-ConfigValue $cfg 'remote' 'baseUrl' '')
    if ($Provider -eq 'custom') { $url = Ask 'Base URL of the server (ending in /v1)' 'http://127.0.0.1:1234/v1' }
    if ($Provider -eq 'custom' -and -not $Model) { $Model = Ask 'Model name the server expects' '' }
    $sw['NoServer'] = $true
    if ($Model) { $sw['Model'] = $Model }
    if ($Provider -eq 'custom' -and $url) { $sw['BaseUrl'] = $url }
    if ($Provider -eq 'remote' -and -not $url) { Say 'Set "remote.baseUrl" in voice-city.config.json first.' Red; exit 1 }
}

Say "Writing VoiceCity.llm.ini for $Provider ..."
& (Join-Path $PSScriptRoot 'voice-city.ps1') @sw
if ($LASTEXITCODE -ne 0) { Say 'voice-city.ps1 stopped with an error: see the message above.' Red; exit 1 }

# ---- 4. the check --------------------------------------------------------------------------------------------------------
Step '4 of 4: the check'
$dr = @{ ModsDir = $ModsDir }
if ($Probe) { $dr['Probe'] = $true }
elseif (-not $NonInteractive -and $keyVars.ContainsKey($Provider) -and (Confirm-Yes 'Send one tiny test request to the model to prove the key works?')) { $dr['Probe'] = $true }
& (Join-Path $PSScriptRoot 'doctor.ps1') @dr
$code = $LASTEXITCODE

Write-Host ''
Say 'Done. Start the game, lock on to a pedestrian with LT and use the LT menu: the model answers.' Cyan
Say 'For better voices and street names, see docs/first-run.md.' Cyan
exit $code
