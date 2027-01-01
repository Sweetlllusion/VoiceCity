#Requires -Version 5.1
<#
.SYNOPSIS
    Voice City model switch: choose who answers the NPCs, then (optionally) start the servers and the game.

.DESCRIPTION
    One screen for the three things a play session needs:
      - which model answers (a local llama-server, a remote server of yours, or a hosted API);
      - the ini the mod reads at start (provider, model, key), written for you;
      - the game, launched with the mod loaded (optional: set "games" in voice-city.config.json).

    The local server is started in its own window when it is the choice, and waited for; a hosted one
    needs its key in .env (DEEPSEEK_API_KEY, OPENAI_API_KEY, ANTHROPIC_API_KEY, ...).
    Your paths and servers are read from voice-city.config.json (see voice-city.config.example.json).

    No arguments: the menu. With -Provider: straight through, so a shortcut can be
    "voice-city.ps1 -Provider local" or "voice-city.ps1 -Provider deepseek".

.PARAMETER Provider
    local (llama), remote, deepseek, openai, openrouter, claude, groq, mistral or custom.

.PARAMETER Model
    Overrides the provider's default model name.

.PARAMETER ApiKey
    Overrides the key in .env.

.PARAMETER BaseUrl
    The server address for custom (and a replacement for any provider's default), ending in /v1.

.PARAMETER Stt
    local or off: speech in (the microphone). Written to VoiceCity.voice.ini.

.PARAMETER Tts
    local or off: voice out (the NPC's spoken words). Written to VoiceCity.voice.ini.

.PARAMETER TtsEngine
    omni (the audio.cpp model, the default) or lux (LuxTTS, started by start-luxtts-server.ps1). Written to VoiceCity.voice.ini.

.PARAMETER NoLaunch
    Only switch the model: no game, no server.

.PARAMETER NoServer
    For local: do not start llama-server (you run it yourself).

.PARAMETER NoVoice
    Do not start the voice server beside the game.

.PARAMETER Game
    The name of a game in "games" of voice-city.config.json (default: "defaultGame").

.PARAMETER GameLauncher
    A launcher script or program to start instead of the configured game.

.PARAMETER DotEnv
    The file with the API keys (default: .env in the repository root).

.EXAMPLE
    .\voice-city.ps1

.EXAMPLE
    .\voice-city.ps1 -Provider deepseek -Model deepseek-chat -NoLaunch
#>
[CmdletBinding()]
param(
    [ValidateSet('local', 'llama', 'remote', 'deepseek', 'openai', 'openrouter', 'claude', 'groq', 'mistral', 'custom')]
    [string] $Provider,
    [string] $Model,
    [string] $ApiKey,
    [string] $BaseUrl,
    [ValidateSet('local', 'off')]
    [string] $Stt,
    [ValidateSet('local', 'off')]
    [string] $Tts,
    [ValidateSet('omni', 'lux')]
    [string] $TtsEngine,
    [switch] $NoLaunch,
    [switch] $NoServer,
    [switch] $NoVoice,
    [string] $Game,
    [string] $GameLauncher,
    [string] $DotEnv
)

$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'common.ps1')
$Config = Get-VoiceCityConfig

# $PSScriptRoot is empty in a param() default when the script runs with -File, so it is done here.
if (-not $DotEnv) { $DotEnv = Join-Path $RepoRoot '.env' }

# The game: -GameLauncher wins, then -Game, then "defaultGame", then the first one in "games". None is fine: no game is started.
if (-not $GameLauncher) {
    $gamesTable = $null
    if ($Config.PSObject.Properties['games']) { $gamesTable = $Config.games }
    if ($gamesTable) {
        $names = @($gamesTable.PSObject.Properties.Name)
        if (-not $Game -and $Config.PSObject.Properties['defaultGame']) { $Game = [string] $Config.defaultGame }
        if (-not $Game -or $names -notcontains $Game) { $Game = $names | Select-Object -First 1 }
        if ($Game) { $GameLauncher = [string] $gamesTable.$Game }
    }
}
# What counts as "the game is running": process names without .exe.
$GameProcesses = @('game_scarlett_master')
if ($Config.PSObject.Properties['gameProcesses'] -and @($Config.gameProcesses).Count -gt 0) {
    $GameProcesses = @($Config.gameProcesses | ForEach-Object { ([string] $_) -replace '\.exe$', '' })
}

# ---------------------------------------------------------------------------
# The pieces
# ---------------------------------------------------------------------------
$Mods      = Get-ModsDir $Config
$Ini       = Join-Path $Mods 'VoiceCity.llm.ini'
$Server    = Join-Path $PSScriptRoot 'start-llm-server.ps1'
$LocalPort = [int] (Get-ConfigValue $Config 'llm' 'port' 8089)
$VoicePort = [int] (Get-ConfigValue $Config 'voice' 'port' 8090)
$LuxPort   = [int] (Get-ConfigValue $Config 'luxtts' 'port' 8092)
$RemoteUrl = [string] (Get-ConfigValue $Config 'remote' 'baseUrl' '')

# What each provider needs. A hosted one with no model of its own asks for one.
$Presets = [ordered]@{
    'local'      = @{ Label = 'Local llama-server'; Where = "http://127.0.0.1:$LocalPort/v1"; Model = '';                    KeyVar = $null;                  Note = 'a model server on this PC, private, no key' }
    'remote'     = @{ Label = [string] (Get-ConfigValue $Config 'remote' 'label' 'Remote server'); Where = $RemoteUrl; Model = [string] (Get-ConfigValue $Config 'remote' 'model' ''); KeyVar = $null; Note = 'a model server on another machine ("remote" in voice-city.config.json)' }
    'deepseek'   = @{ Label = 'DeepSeek';           Where = 'https://api.deepseek.com/v1';   Model = 'deepseek-chat';        KeyVar = 'DEEPSEEK_API_KEY';     Note = 'cheap and quick; key from .env' }
    'openai'     = @{ Label = 'OpenAI';             Where = 'https://api.openai.com/v1';     Model = 'gpt-4o-mini';          KeyVar = 'OPENAI_API_KEY';       Note = 'OPENAI_API_KEY in .env' }
    'openrouter' = @{ Label = 'OpenRouter';         Where = 'https://openrouter.ai/api/v1';  Model = '';                     KeyVar = 'OPENROUTER_API_KEY';   Note = 'one key, many models; name one' }
    'claude'     = @{ Label = 'Claude';             Where = 'https://api.anthropic.com/v1';  Model = 'claude-haiku-4-5';     KeyVar = 'ANTHROPIC_API_KEY';    Note = 'ANTHROPIC_API_KEY in .env' }
    'groq'       = @{ Label = 'Groq';               Where = 'https://api.groq.com/openai/v1'; Model = 'llama-3.3-70b-versatile'; KeyVar = 'GROQ_API_KEY';    Note = 'very fast; key from .env' }
    'mistral'    = @{ Label = 'Mistral';            Where = 'https://api.mistral.ai/v1';     Model = 'mistral-small-latest'; KeyVar = 'MISTRAL_API_KEY';      Note = 'MISTRAL_API_KEY in .env' }
    'custom'     = @{ Label = 'Another server';     Where = '';                              Model = '';                     KeyVar = $null;                  Note = 'a base URL and model of your own' }
}

# ---------------------------------------------------------------------------
# Small helpers
# ---------------------------------------------------------------------------
function Write-Rule { Write-Host ('-' * 66) -ForegroundColor DarkGray }
function Write-Head {
    Write-Host ''
    Write-Host ('=' * 66) -ForegroundColor DarkCyan
    Write-Host '  Voice City  -  Model Switch' -ForegroundColor Cyan
    Write-Host ('=' * 66) -ForegroundColor DarkCyan
}
function Write-Pair([string] $Name, [string] $Value, [string] $Color = 'Gray') {
    Write-Host ('  {0,-13}' -f $Name) -NoNewline -ForegroundColor DarkGray
    Write-Host $Value -ForegroundColor $Color
}
function Write-Err([string] $Text)  { Write-Host "  ! $Text" -ForegroundColor Red }
function Write-Note([string] $Text) { Write-Host "  $Text" -ForegroundColor DarkGray }
function Write-Ok([string] $Text)   { Write-Host "  $Text" -ForegroundColor Green }

function Read-DotEnv {
    $map = @{}
    if (Test-Path -LiteralPath $DotEnv) {
        foreach ($line in Get-Content -LiteralPath $DotEnv) {
            if ($line -match '^\s*#' -or $line -notmatch '=') { continue }
            $k, $v = $line -split '=', 2
            $map[$k.Trim()] = $v.Trim().Trim('"').Trim("'")
        }
    }
    return $map
}

function Read-Ini {
    $map = @{}
    if (Test-Path -LiteralPath $Ini) {
        foreach ($line in Get-Content -LiteralPath $Ini) {
            if ($line -match '^\s*#' -or $line -notmatch '=') { continue }
            $k, $v = $line -split '=', 2
            if ($k.Trim()) { $map[$k.Trim()] = $v.Trim() }
        }
    }
    return $map
}

function Test-Port([int] $Port, [string] $HostName = '127.0.0.1') {
    try {
        $client = New-Object Net.Sockets.TcpClient
        $client.Connect($HostName, $Port)
        $client.Close()
        return $true
    } catch { return $false }
}

function Get-GameProcess { return @(Get-Process -Name $GameProcesses -ErrorAction SilentlyContinue) }

# ---------------------------------------------------------------------------
# The ini: what the mod reads at start
# ---------------------------------------------------------------------------
function Write-ModelIni {
    param([string] $ProviderName, [string] $ModelName, [string] $Where, [string] $Key, [int] $TimeoutMs, [int] $WaitMs,
          [string] $Reasoning = 'on')

    $old = Read-Ini
    $keep = {
        param([string] $K, [string] $Fallback)
        if ($old.ContainsKey($K) -and $old[$K]) { return $old[$K] }
        return $Fallback
    }

    $text = @"
# Written by voice-city.ps1 (Voice City - Model Switch). Edit it by hand and it stays.
# provider= picks who answers: llama (this PC), or a hosted API with api_key=.
# The 8 key turns the model on and off in the game; enabled=0 keeps the scripted dialogue.
enabled=1
provider=$ProviderName
model=$ModelName
base_url=$Where
api_key=$Key
# A request's longest wait, and how long an NPC waits for the model once you stop speaking (ms).
timeout_ms=$TimeoutMs
wait_ms=$WaitMs
# off: the server runs with reasoning on (a llama-server started plainly), so every request asks its chat template
# not to think. start-llm-server.ps1 starts with --reasoning off and does not need it.
reasoning=$Reasoning
# Sampling.
temperature=$(& $keep 'temperature' '0.7')
top_p=$(& $keep 'top_p' '0.8')
top_k=$(& $keep 'top_k' '20')
presence_penalty=$(& $keep 'presence_penalty' '0')
max_tokens=$(& $keep 'max_tokens' '160')
"@
    # Every other key of the old file (acts, memory_minutes, long_term_memory, speak_first... all the launcher's Settings tab edits) is kept
    # as it was: only the keys above are this script's. (Comments are not kept: settings.schema.json describes every key.)
    $owned = 'enabled','provider','model','base_url','api_key','timeout_ms','wait_ms','reasoning','temperature','top_p','top_k','presence_penalty','max_tokens'
    $extra = @()
    if (Test-Path -LiteralPath $Ini) {
        foreach ($line in Get-Content -LiteralPath $Ini) {
            if ($line -match '^\s*#' -or $line -notmatch '=') { continue }
            $k = ($line -split '=', 2)[0].Trim()
            if ($k -and ($owned -notcontains $k)) { $extra += $line.TrimEnd() }
        }
    }
    if ($extra.Count -gt 0) {
        $text = $text.TrimEnd() + "`n# The rest of the file, as it was (the launcher's Settings tab edits these).`n" + ($extra -join "`n") + "`n"
    }
    New-Item -ItemType Directory -Force -Path $Mods | Out-Null
    if (Test-Path -LiteralPath $Ini) { Copy-Item -LiteralPath $Ini "$Ini.bak" -Force }
    # No BOM, CRLF: the mod's reader is a plain fgets/sscanf.
    [IO.File]::WriteAllText($Ini, ($text -replace "`r?`n", "`r`n"), (New-Object Text.UTF8Encoding($false)))
}

# ---------------------------------------------------------------------------
# The voice ini: which of the two directions are on (mic= speech in, tts= voice out)
# ---------------------------------------------------------------------------
function Write-VoiceIni {
    param([string] $Stt, [string] $Tts, [string] $TtsEngine)
    if (-not $Stt -and -not $Tts -and -not $TtsEngine) { return }  # nothing asked: the file stays as it is
    $voiceIni = Join-Path $Mods 'VoiceCity.voice.ini'
    $lines = @()
    if (Test-Path -LiteralPath $voiceIni) { $lines = @(Get-Content -LiteralPath $voiceIni) }
    if ($lines.Count -eq 0) {
        $lines = @('# Voice City voice: speech-to-text and text-to-speech (start-voice-server.ps1 makes the key).',
                   'enabled=1', "base_url=http://127.0.0.1:$VoicePort", 'tts_model=omni', 'stt_model=stt')
    }
    # $mic and $tts would be the parameters themselves (names are case-insensitive in PowerShell), so: $micVal.
    $micVal = if ($Stt -eq 'off') { '0' } else { '1' }
    $ttsVal = if ($Tts -eq 'off') { '0' } else { '1' }
    $out = @()
    $sawMic = $false
    $sawTts = $false
    foreach ($l in $lines) {
        if ($l -match '^\s*enabled\s*=') { $out += 'enabled=1' }
        elseif ($l -match '^\s*mic\s*=') { $out += "mic=$micVal"; $sawMic = $true }
        elseif ($l -match '^\s*tts\s*=') { $out += "tts=$ttsVal"; $sawTts = $true }
        elseif ($TtsEngine -and $l -match '^\s*(tts_base_url|tts_model|tts_library)\s*=') { continue }  # the engine lines below replace them
        else { $out += $l }
    }
    if (-not $sawMic) { $out += "mic=$micVal" }
    if (-not $sawTts) { $out += "tts=$ttsVal" }
    # Omni: the shared base_url and tts_model=omni (audio.cpp). Lux: its own address on the LuxTTS port, tts_model=lux, and no
    # voice library (LuxTTS keeps no voices by name: each line is sent with its voice's recording from VoiceCity.refs).
    if ($TtsEngine -eq 'lux') { $out += 'tts_model=lux', "tts_base_url=http://127.0.0.1:$LuxPort", 'tts_library=off' }
    elseif ($TtsEngine -eq 'omni') { $out += 'tts_model=omni' }
    [IO.File]::WriteAllText($voiceIni, (($out -join "`r`n") + "`r`n"), (New-Object Text.UTF8Encoding($false)))
    Write-Ok "voice: speech in $Stt, voice out $Tts$(if ($TtsEngine) { " ($TtsEngine)" })"
    Write-Pair 'voice ini' $voiceIni
}

# ---------------------------------------------------------------------------
# Switching
# ---------------------------------------------------------------------------
function Set-Model {
    param([string] $Name, [string] $ModelName, [string] $Where)

    $preset = $Presets[$Name]
    if (-not $preset) { throw "unknown provider: $Name" }

    if (-not $ModelName) { $ModelName = $preset['Model'] }
    if (-not $Where)     { $Where = $BaseUrl }
    if (-not $Where)     { $Where = $preset['Where'] }

    # The local llama-server ignores the model name; every hosted one needs it.
    if (-not $ModelName -and $Name -ne 'local' -and $Name -ne 'remote') {
        $ModelName = Read-Host "  model name for $($preset['Label'])"
        if (-not $ModelName) { throw "$Name needs a model name" }
    }
    if (-not $Where -and $Name -eq 'remote') { throw 'remote has no "baseUrl" in voice-city.config.json' }
    if (-not $Where) {
        $Where = Read-Host "  base URL for $($preset['Label']) (for example https://my-host/v1)"
        if (-not $Where) { throw "$Name needs a base URL" }
    }

    # The key: local keeps the one llama-server wrote (start-llm-server.ps1 renews it anyway); a hosted API
    # takes its own from .env.
    if ($Name -eq 'local') {
        $key = (Read-Ini)['api_key']
        if ($key -notmatch '^[0-9a-f]{32,}$') { $key = '' }  # not a llama-server key: llm-server writes one
    } elseif ($Name -eq 'remote') {
        $key = $ApiKey
        if (-not $key) { $key = (Read-DotEnv)['VOICECITY_REMOTE_API_KEY'] }
        if (-not $key) { $key = '' }  # a server on your own network often runs without one
    } elseif ($preset['KeyVar']) {
        $key = $ApiKey
        if (-not $key) { $key = (Read-DotEnv)[$preset['KeyVar']] }
        if (-not $key) { throw "$($preset['KeyVar']) is not in $DotEnv" }
    } else {
        $key = $ApiKey
        if (-not $key) { $key = (Read-DotEnv)['VOICECITY_API_KEY'] }
        if (-not $key) { $key = '' }
    }

    # A local server answers from RAM in a second or two; a hosted one is a network away, and a remote one has
    # another machine's queue in front of it.
    if ($Name -eq 'local') { $timeout = 20000; $wait = 3000 }
    elseif ($Name -eq 'remote') { $timeout = 30000; $wait = 5000 }
    else { $timeout = 30000; $wait = 4000 }
    $iniName = if ($Name -eq 'local' -or $Name -eq 'remote') { 'llama' } else { $Name }
    # "remote": { "reasoning": "off" } when that server was started plainly (reasoning on), so every request has to ask for none.
    $reasoning = 'on'
    if ($Name -eq 'remote') { $reasoning = [string] (Get-ConfigValue $Config 'remote' 'reasoning' 'on') }
    Write-ModelIni -ProviderName $iniName -ModelName $ModelName -Where $Where -Key $key -TimeoutMs $timeout -WaitMs $wait -Reasoning $reasoning

    Write-Ok "model: $($preset['Label'])"
    Write-Pair 'address' $Where
    if ($ModelName) { Write-Pair 'name' $ModelName }
    if ($Name -eq 'local' -or ($Name -eq 'remote' -and -not $key)) { Write-Pair 'key' 'none needed' } else { Write-Pair 'key' "set ($($key.Length) characters)" }
    Write-Pair 'ini' $Ini
}

function Start-LocalServer {
    if ($NoLaunch) { Write-Note 'not starting llama-server (NoLaunch)'; return }
    if ($NoServer) { Write-Note 'not starting llama-server (NoServer)'; return }
    if (Test-Port $LocalPort) {
        Write-Note "llama-server already answers on 127.0.0.1:$LocalPort"
        return
    }
    if (-not (Get-ConfigValue $Config 'llm' 'exe') -or -not (Get-ConfigValue $Config 'llm' 'model')) {
        Write-Err 'no local model server set up: "llm.exe" and "llm.model" in voice-city.config.json (docs/language-models.md). Pick a hosted model, or start your own server and use -NoServer.'
        return
    }
    $launch = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $Server)
    Start-Process -FilePath 'powershell.exe' -ArgumentList $launch -WorkingDirectory $PSScriptRoot | Out-Null
    Write-Host '  llama-server is loading' -NoNewline
    for ($i = 0; $i -lt 240; $i++) {
        if (Test-Port $LocalPort) { Write-Host ' ready.' -ForegroundColor Green; return }
        if ($i % 10 -eq 0) { Write-Host '.' -NoNewline }
        Start-Sleep -Milliseconds 500
    }
    Write-Host ''
    Write-Err "no answer on port $LocalPort after two minutes; the game can start anyway (the mod retries)"
}

# The voice server (start-voice-server.ps1: speech-to-text for the microphone, text-to-speech for the NPC's own words).
# It is optional: without it the mod only loses push to talk and free-text answers. It starts when
# VoiceCity.voice.ini says enabled=1 and "voice.exe" is set in voice-city.config.json.
# The LuxTTS speech server, when the voice engine is lux and voice out is on. Omni needs none of it (audio.cpp serves it).
function Start-LuxServer {
    if ($NoLaunch -or $NoVoice) { return }
    if ($TtsEngine -ne 'lux' -or $Tts -eq 'off') { return }
    if (-not (Get-ConfigValue $Config 'luxtts' 'python')) { Write-Note 'voice: no "luxtts" in voice-city.config.json, so LuxTTS is not started'; return }
    if (Test-Port $LuxPort) { Write-Note "LuxTTS already answers on 127.0.0.1:$LuxPort"; return }
    Start-Process -FilePath 'powershell.exe' -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Join-Path $PSScriptRoot 'start-luxtts-server.ps1')) -WorkingDirectory $PSScriptRoot | Out-Null
    Write-Host '  LuxTTS is starting' -NoNewline
    for ($i = 0; $i -lt 120; $i++) {
        if (Test-Port $LuxPort) { Write-Host ' ready.' -ForegroundColor Green; return }
        Write-Host '.' -NoNewline
        Start-Sleep -Milliseconds 1000
    }
    Write-Host ''
    Write-Err "no answer on port $LuxPort from LuxTTS; the game can start anyway (the voice may be silent)"
}

function Start-VoiceServer {
    if ($NoLaunch -or $NoVoice) { return }
    $voiceIni = Join-Path $Mods 'VoiceCity.voice.ini'
    $voiceScript = Join-Path $PSScriptRoot 'start-voice-server.ps1'
    if (-not (Get-ConfigValue $Config 'voice' 'exe')) { Write-Note 'voice: no "voice.exe" in voice-city.config.json, so no voice server is started'; return }
    if (-not (Test-Path -LiteralPath $voiceIni)) { Write-Note 'voice: not set up yet (no VoiceCity.voice.ini: run the game once, or pass -Stt/-Tts)'; return }
    if (-not ((Get-Content -LiteralPath $voiceIni) -match '^\s*enabled\s*=\s*1')) { return }
    $vlines = @(Get-Content -LiteralPath $voiceIni)
    if (($vlines -match '^\s*mic\s*=\s*0') -and ($vlines -match '^\s*tts\s*=\s*0')) {
        Write-Note 'voice: both directions are off (mic=0, tts=0): no voice server'
        return
    }
    if (Test-Port $VoicePort) { Write-Note "the voice server already answers on 127.0.0.1:$VoicePort"; return }
    Start-Process -FilePath 'powershell.exe' -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $voiceScript) -WorkingDirectory $PSScriptRoot | Out-Null
    Write-Host '  the voice server is starting' -NoNewline
    for ($i = 0; $i -lt 40; $i++) {
        if (Test-Port $VoicePort) { Write-Host ' ready (its models load on first use).' -ForegroundColor Green; return }
        Write-Host '.' -NoNewline
        Start-Sleep -Milliseconds 500
    }
    Write-Host ''
    Write-Err "no answer on port $VoicePort; the game can start anyway (no voice, no free text)"
}

function Start-Game {
    if ($NoLaunch) { Write-Note 'not launching the game (NoLaunch)'; return }
    $game = Get-GameProcess
    if ($game.Count -gt 0) {
        Write-Note "The game is already running (pid $($game[0].Id)): a model change applies at its next start."
        return
    }
    if (-not $GameLauncher) {
        Write-Note 'no game set in voice-city.config.json ("games"): start the game yourself, the mod reads the ini when it loads.'
        return
    }
    if (-not (Test-Path -LiteralPath $GameLauncher)) { throw "no game launcher at $GameLauncher" }
    $dir = Split-Path -Parent (Resolve-Path -LiteralPath $GameLauncher)
    if ($GameLauncher -match '\.ps1$') {
        Start-Process -FilePath 'powershell.exe' -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $GameLauncher) -WorkingDirectory $dir | Out-Null
    } else {
        Start-Process -FilePath $GameLauncher -WorkingDirectory $dir | Out-Null
    }
    Write-Ok 'The game is starting (its own window).'
    Write-Note "the mod's log: $(Join-Path $Mods 'VoiceCity.log') - each turn says 'answered in N ms', or 'from the script'"
}

# ---------------------------------------------------------------------------
# The screen
# ---------------------------------------------------------------------------
function Show-State {
    $ini = Read-Ini
    $name = $ini['provider']
    if (-not $name) { $name = 'llama' }

    $game = Get-GameProcess
    if ($game.Count -gt 0) { Write-Pair 'game' "running (pid $($game[0].Id))" 'Yellow' } else { Write-Pair 'game' 'not running' }

    if ($name -eq 'llama' -or $name -eq 'local') {
        $where = $ini['base_url']
        if ($where -and $where -notmatch '127\.0\.0\.1|localhost') {
            Write-Pair 'model' "llama-server at $where" 'Cyan'
            Write-Pair 'address' $where
        } else {
            Write-Pair 'model' 'local llama-server' 'Cyan'
            Write-Pair 'address' "http://127.0.0.1:$LocalPort/v1"
        }
    } else {
        $preset = $Presets[$name]
        $label = if ($preset) { $preset['Label'] } else { $name }
        Write-Pair 'model' "$label ($name)" 'Cyan'
        $where = $ini['base_url']
        if (-not $where -and $preset) { $where = $preset['Where'] }
        if ($where) { Write-Pair 'address' $where }
    }
    if ($ini['model']) { Write-Pair 'name' $ini['model'] }
    if ($ini['api_key']) { Write-Pair 'key' "set ($($ini['api_key'].Length) characters)" 'Green' }
    else { Write-Pair 'key' 'none' 'DarkYellow' }
    if (Test-Port $LocalPort) { Write-Pair 'llama-server' "up on 127.0.0.1:$LocalPort" 'Green' }
    else { Write-Pair 'llama-server' "down (port $LocalPort closed)" }

    # The voice side: speech in (the microphone, transcribed) and voice out (the NPC's free words, spoken).
    $vIni = Join-Path $Mods 'VoiceCity.voice.ini'
    if (Test-Path -LiteralPath $vIni) {
        $vlines = @(Get-Content -LiteralPath $vIni)
        $inState = if ($vlines -match '^\s*mic\s*=\s*0') { 'off' } else { 'on' }
        $outState = if ($vlines -match '^\s*tts\s*=\s*0') { 'off' } else { 'on' }
        Write-Pair 'voice' "speech in $inState, voice out $outState"
        if (Test-Port $VoicePort) { Write-Pair 'voice server' "up on 127.0.0.1:$VoicePort" 'Green' }
        else { Write-Pair 'voice server' "down (port $VoicePort closed)" }
    } else {
        Write-Pair 'voice' 'not set up (no VoiceCity.voice.ini)'
    }
}

function Show-Menu {
    Write-Head
    Write-Rule
    Show-State
    Write-Rule
    Write-Host '   1  Local llama-server   a model server on this PC, private, no key' -ForegroundColor White
    Write-Host '   2  DeepSeek             api.deepseek.com, key from .env' -ForegroundColor White
    Write-Host '   3  Another provider     openai, openrouter, claude, groq, mistral, custom' -ForegroundColor White
    if ($RemoteUrl) { Write-Host ('   4  {0,-20}{1}' -f $Presets['remote']['Label'], $RemoteUrl) -ForegroundColor White }
    Write-Host '   S  Show the ini        the whole file' -ForegroundColor DarkGray
    Write-Host '   Q  Quit' -ForegroundColor DarkGray
    Write-Rule
    Write-Host '  Enter keeps the model shown above and just launches the game.' -ForegroundColor DarkGray
    Write-Host ''
}

function Select-OtherProvider {
    $names = @('openai', 'openrouter', 'claude', 'groq', 'mistral', 'custom')
    Write-Host ''
    for ($i = 0; $i -lt $names.Count; $i++) {
        $p = $Presets[$names[$i]]
        Write-Host ('   {0}  {1,-15} {2}' -f ($i + 1), $p['Label'], $p['Note']) -ForegroundColor White
    }
    Write-Host '   Q  back' -ForegroundColor DarkGray
    $answer = Read-Host '  which'
    if ($answer -match '^[Qq]$') { return '' }
    $index = 0
    if (-not [int]::TryParse($answer, [ref] $index) -or $index -lt 1 -or $index -gt $names.Count) {
        Write-Err 'not one of the numbers'
        return ''
    }
    return $names[$index - 1]
}

function Invoke-Choice {
    param([string] $Name)
    Set-Model -Name $Name
    Write-VoiceIni -Stt $Stt -Tts $Tts -TtsEngine $TtsEngine
    if ($Name -eq 'local') { Start-LocalServer }
    Start-VoiceServer
    Start-LuxServer
    Start-Game
}

# ---------------------------------------------------------------------------
# Go
# ---------------------------------------------------------------------------
try {
    if ($Provider -eq 'llama') { $Provider = 'local' }

    if ($Provider) {  # a shortcut passes -Provider and gets no questions
        Write-Head
        Set-Model -Name $Provider -ModelName $Model
        Write-VoiceIni -Stt $Stt -Tts $Tts -TtsEngine $TtsEngine
        if ($Provider -eq 'local') { Start-LocalServer }
        Start-VoiceServer
        Start-LuxServer
        Start-Game
        exit 0
    }

    :menu while ($true) {
        Show-Menu
        $answer = Read-Host '  choose'
        switch -Regex ($answer) {
            '^1$' { Invoke-Choice 'local';    break menu }
            '^2$' { Invoke-Choice 'deepseek'; break menu }
            '^3$' {
                $other = Select-OtherProvider
                if ($other) { Invoke-Choice $other; break menu }
                continue
            }
            '^4$' {
                if ($RemoteUrl) { Invoke-Choice 'remote'; break menu }
                Write-Err 'no "remote" server in voice-city.config.json'
                continue
            }
            '^[Ss]$' {
                if (Test-Path -LiteralPath $Ini) {
                    Write-Host ''
                    Get-Content -LiteralPath $Ini | ForEach-Object {
                        $line = $_
                        if ($line -match '^(\s*api_key\s*=\s*)(.+)$' -and $matches[2].Trim().Length -gt 10) {
                            # masked: this screen may end up in a screenshot
                            $k = $matches[2].Trim()
                            $line = $matches[1] + $k.Substring(0, 6) + '...' + $k.Substring($k.Length - 4) + '   (masked)'
                        }
                        Write-Host "   $line" -ForegroundColor DarkGray
                    }
                    Write-Note $Ini
                } else {
                    Write-Err "no ini yet at $Ini (it is written on the first switch)"
                }
                Read-Host '  Enter to go back' | Out-Null
                continue
            }
            '^[Qq]$' { exit 0 }
            '^\s*$' {
                $ini = Read-Ini
                $name = $ini['provider']
                # A llama-server that is not this PC's (base_url away from 127.0.0.1) means do not start one here.
                $where = $ini['base_url']
                $localOne = (-not $where) -or ($where -match '127\.0\.0\.1|localhost')
                if ((-not $name -or $name -eq 'llama') -and $localOne) { Start-LocalServer }
                Start-VoiceServer
                Start-Game
                break menu
            }
            default { Write-Err '1, 2, 3, 4, S or Q'; Start-Sleep -Milliseconds 900 }
        }
    }
    exit 0
} catch {
    Write-Host ''
    Write-Err $_.Exception.Message
    Write-Note "the ini before this run is $Ini.bak"
    exit 1
}
