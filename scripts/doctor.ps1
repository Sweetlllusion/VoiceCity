<#
.SYNOPSIS
    Checks a Voice City install and says what works, what is missing, and what to do next.

.DESCRIPTION
    Read-only: it changes nothing. It looks at the mods folder (plugin, ViceHook, inis), the language model (provider, key, is the
    server up), the voice servers, and which game-derived data files exist, then names the "level" you are at:

      level 1  Basic    the language model answers (invented personas, the game's recorded lines, subtitles)
      level 2  Voice    + speech in and/or out through a working STT/TTS server (NPCs speak in a generic voice)
      level 3  Full     + the data made from your own game (each NPC's real voice cloned, a persona per voice, names)

.PARAMETER Probe
    Also send one tiny request to the language model (a few tokens) to prove the key, the model name and the address work.

.PARAMETER ModsDir
    The mods folder (default: voice-city.config.json, then the first of larp, victory, darner).

.EXAMPLE
    .\doctor.ps1
.EXAMPLE
    .\doctor.ps1 -Probe
#>
[CmdletBinding()]
param(
    [switch] $Probe,
    [string] $ModsDir
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
try { [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12 } catch { }

$Config = Get-VoiceCityConfig
if (-not $ModsDir) { $ModsDir = Get-ModsDir $Config }
$script:Problems = 0
$script:Warnings = 0
$script:Next = New-Object System.Collections.Generic.List[string]

function Write-Ok([string] $Text)   { Write-Host "  [ok]  $Text" -ForegroundColor Green }
function Write-Warn([string] $Text) { Write-Host "  [!]   $Text" -ForegroundColor Yellow; $script:Warnings++ }
function Write-Bad([string] $Text)  { Write-Host "  [X]   $Text" -ForegroundColor Red; $script:Problems++ }
function Write-Info([string] $Text) { Write-Host "  [-]   $Text" -ForegroundColor DarkGray }
function Add-Next([string] $Text)   { if (-not $script:Next.Contains($Text)) { $script:Next.Add($Text) } }
function Write-Section([string] $Text) { Write-Host ''; Write-Host $Text -ForegroundColor Cyan }

function Read-IniFile([string] $Path) {
    $map = @{}
    if (Test-Path -LiteralPath $Path) {
        foreach ($line in Get-Content -LiteralPath $Path) {
            if ($line -match '^\s*#' -or $line -notmatch '=') { continue }
            $k, $v = $line -split '=', 2
            if ($k.Trim()) { $map[$k.Trim()] = $v.Trim() }   # a later key wins, as in the plugin
        }
    }
    return $map
}

function Test-Tcp([string] $Url) {
    try {
        $u = [Uri] $Url
        $client = New-Object Net.Sockets.TcpClient
        $task = $client.ConnectAsync($u.Host, $u.Port)
        $done = $task.Wait(1500) -and $client.Connected
        $client.Close()
        return $done
    } catch { return $false }
}

function Test-Http([string] $Url) {
    try {
        $r = Invoke-WebRequest -Uri $Url -UseBasicParsing -TimeoutSec 4
        return [int] $r.StatusCode
    } catch {
        if ($_.Exception.Response) { return [int] $_.Exception.Response.StatusCode }
        return 0
    }
}

Write-Host ''
Write-Host '  Voice City - doctor' -ForegroundColor Cyan
Write-Host ('  ' + ('-' * 60)) -ForegroundColor DarkGray

# ---------------------------------------------------------------------------
Write-Section '1. The plugin and the mods folder'
if (-not (Test-Path -LiteralPath $ModsDir)) {
    Write-Bad "no mods folder at $ModsDir"
    Add-Next 'Set "modsDir" in voice-city.config.json to the folder that holds ViceHook.dll (docs/installing.md).'
} else {
    Write-Ok "mods folder: $ModsDir"
    if (Test-Path -LiteralPath (Join-Path $ModsDir 'ViceHook.dll')) { Write-Ok 'ViceHook.dll is there' }
    else { Write-Warn 'no ViceHook.dll in this folder: is it the loader''s mods folder?'; Add-Next 'Check "modsDir": it must be the folder your loader reads plugins from.' }
    if (Test-Path -LiteralPath (Join-Path $ModsDir 'VoiceCity.asi')) { Write-Ok 'VoiceCity.asi is installed' }
    else { Write-Bad 'VoiceCity.asi is not in the mods folder'; Add-Next 'Build the plugin (docs/building.md) and copy VoiceCity.asi into the mods folder, or run scripts\setup.ps1.' }
    foreach ($name in 'ViceVersa', 'SpeechWatch') {
        if (Test-Path -LiteralPath (Join-Path $ModsDir "$name.asi")) {
            Write-Bad "the old $name.asi is still there: remove it"
            Add-Next 'Run scripts\migrate-from-old-name.ps1 (it retires the old plugin and renames your files).'
        }
    }
    $old = @(Get-ChildItem -LiteralPath $ModsDir -Force -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '^(ViceVersa|SpeechWatch)\.' -and $_.Name -notlike '*.asi*' })
    if ($old.Count -gt 0) { Write-Info "$($old.Count) file(s) still carry an old name (the plugin renames them when it loads)" }
}

# ---------------------------------------------------------------------------
Write-Section '2. The language model'
$llmIni = Join-Path $ModsDir 'VoiceCity.llm.ini'
$llm = Read-IniFile $llmIni
$level1 = $false
if (-not (Test-Path -LiteralPath $llmIni)) {
    Write-Warn 'no VoiceCity.llm.ini yet (the plugin writes it the first time the game starts with it)'
    Add-Next 'Choose a model: scripts\setup.ps1, or scripts\voice-city.ps1 -Provider deepseek -NoLaunch (docs/language-models.md).'
} else {
    $provider = if ($llm['provider']) { $llm['provider'].ToLower() } else { 'llama' }
    if ($provider -eq 'local') { $provider = 'llama' }
    if ($provider -eq 'anthropic') { $provider = 'claude' }
    $defaults = @{
        llama = @('http://127.0.0.1:8089/v1', ''); ollama = @('http://127.0.0.1:11434/v1', ''); lmstudio = @('http://127.0.0.1:1234/v1', '')
        openai = @('https://api.openai.com/v1', 'gpt-4o-mini'); deepseek = @('https://api.deepseek.com/v1', 'deepseek-chat')
        openrouter = @('https://openrouter.ai/api/v1', ''); claude = @('https://api.anthropic.com/v1', 'claude-haiku-4-5')
        groq = @('https://api.groq.com/openai/v1', 'llama-3.3-70b-versatile'); mistral = @('https://api.mistral.ai/v1', 'mistral-small-latest')
        custom = @('', '')
    }
    $local = @('llama', 'ollama', 'lmstudio')
    if (-not $defaults.ContainsKey($provider)) {
        Write-Bad "unknown provider '$provider' in VoiceCity.llm.ini"
    } else {
        $base = if ($llm['base_url']) { $llm['base_url'].TrimEnd('/') } else { $defaults[$provider][0] }
        $model = if ($llm['model']) { $llm['model'] } else { $defaults[$provider][1] }
        $key = $llm['api_key']
        Write-Info "provider $provider at $base$(if ($model) { ", model $model" })"
        if ($llm['enabled'] -eq '0') { Write-Warn 'enabled=0: the model is off, NPCs only use the game''s recorded lines' }
        $needKey = $local -notcontains $provider -and $provider -ne 'custom'
        $needModel = @('ollama', 'lmstudio', 'openrouter', 'custom') -contains $provider
        $ready = $true
        if (-not $base) { Write-Bad 'provider custom needs base_url='; $ready = $false }
        if ($needModel -and -not $model) { Write-Bad "provider $provider needs model= in VoiceCity.llm.ini"; $ready = $false }
        if ($needKey -and -not $key) { Write-Bad "provider $provider needs api_key= (put the key in .env, then run scripts\voice-city.ps1 -Provider $provider -NoLaunch)"; $ready = $false }
        if ($provider -eq 'llama' -and -not $key -and $base -match '127\.0\.0\.1|localhost') { Write-Info 'no api_key yet: scripts\start-llm-server.ps1 makes one on its first run' }
        if ($ready -and $local -contains $provider -or ($ready -and $base -match '127\.0\.0\.1|localhost')) {
            if (Test-Tcp $base) { Write-Ok "the server answers on $base" }
            else {
                Write-Warn "nothing answers on $base (start the model server first)"
                Add-Next 'Start the model server (the launcher''s Play button, or scripts\start-llm-server.ps1).'
            }
        }
        if ($ready) {
            if ($Probe) {
                $sw = [Diagnostics.Stopwatch]::StartNew()
                try {
                    $headers = @{}
                    if ($provider -eq 'claude') {
                        $headers['x-api-key'] = $key; $headers['anthropic-version'] = '2023-06-01'
                        $body = @{ model = $model; max_tokens = 8; messages = @(@{ role = 'user'; content = 'Say hi.' }) } | ConvertTo-Json -Depth 5
                        $uri = "$base/messages"
                    } else {
                        if ($key) { $headers['Authorization'] = "Bearer $key" }
                        $req = @{ max_tokens = 8; messages = @(@{ role = 'user'; content = 'Say hi.' }) }
                        if ($model) { $req['model'] = $model }
                        $body = $req | ConvertTo-Json -Depth 5
                        $uri = "$base/chat/completions"
                    }
                    $r = Invoke-RestMethod -Uri $uri -Method Post -Headers $headers -Body $body -ContentType 'application/json' -TimeoutSec 60
                    $sw.Stop()
                    Write-Ok "the model answered in $([int] $sw.ElapsedMilliseconds) ms"
                    if ($llm['wait_ms'] -and [int] $llm['wait_ms'] -lt $sw.ElapsedMilliseconds -and $local -notcontains $provider) {
                        Write-Info "wait_ms=$($llm['wait_ms']) is shorter than that: a menu choice may fall back to the script; raise wait_ms (docs/language-models.md)"
                    }
                    $level1 = $true
                } catch {
                    $code = ''
                    if ($_.Exception.Response) { $code = " (HTTP $([int] $_.Exception.Response.StatusCode))" }
                    Write-Bad "the probe request failed$code`: $($_.Exception.Message)"
                    Add-Next 'Fix the provider, key, model name or address, then run doctor.ps1 -Probe again.'
                }
            } else {
                Write-Info 'run with -Probe to send one tiny request and prove the key, model and address'
                $level1 = $true
            }
        }
    }
}

# ---------------------------------------------------------------------------
Write-Section '3. Voice (optional): speech in and out'
$voiceIni = Join-Path $ModsDir 'VoiceCity.voice.ini'
$voice = Read-IniFile $voiceIni
$level2 = $false
$refsDir = Join-Path $ModsDir 'VoiceCity.refs'
if (-not (Test-Path -LiteralPath $voiceIni)) {
    Write-Info 'no VoiceCity.voice.ini: voice is off. NPCs answer in free words shown as subtitles; nothing is spoken and you cannot talk into a microphone (docs/voice.md to add voice)'
    Add-Next 'Optional: add a voice (docs/voice.md): copy config\VoiceCity.voice.ini.sample to VoiceCity.voice.ini and set up a speech server.'
} elseif ($voice['enabled'] -eq '0') {
    Write-Info 'voice is switched off (enabled=0)'
} else {
    $base = if ($voice['base_url']) { $voice['base_url'].TrimEnd('/') } else { 'http://127.0.0.1:8090' }
    $micOn = $voice['mic'] -ne '0'
    $ttsOn = $voice['tts'] -ne '0'
    $sttProvider = if ($voice['stt_provider']) { $voice['stt_provider'] } else { 'audiocpp' }
    $ttsProvider = if ($voice['tts_provider']) { $voice['tts_provider'].ToLower() } else { 'audiocpp' }
    $sttBase = if ($voice['stt_base_url']) { $voice['stt_base_url'].TrimEnd('/') } else { $base }
    $ttsBase = if ($voice['tts_base_url']) { $voice['tts_base_url'].TrimEnd('/') } else { $base }
    $sttUp = $false; $ttsUp = $false
    if ($micOn) {
        if (Test-Tcp $sttBase) { Write-Ok "speech-to-text server answers on $sttBase ($sttProvider)"; $sttUp = $true }
        else { Write-Warn "nothing answers on $sttBase for speech-to-text"; Add-Next 'Start the voice server (scripts\start-voice-server.ps1, or the launcher''s Play button).' }
    } else { Write-Info 'speech in is off (mic=0)' }
    if ($ttsOn) {
        if (Test-Tcp $ttsBase) { Write-Ok "text-to-speech server answers on $ttsBase ($ttsProvider)"; $ttsUp = $true }
        else { Write-Warn "nothing answers on $ttsBase for text-to-speech"; Add-Next 'Start the voice server (scripts\start-voice-server.ps1, or the launcher''s Play button).' }
    } else { Write-Info 'voice out is off (tts=0)' }
    $level2 = $sttUp -or $ttsUp
    if ($ttsOn -and $ttsProvider -eq 'audiocpp') {
        $refs = @(); if (Test-Path -LiteralPath $refsDir) { $refs = @(Get-ChildItem -LiteralPath $refsDir -Filter *.wav -ErrorAction SilentlyContinue) }
        $hasMale = Test-Path -LiteralPath (Join-Path $refsDir 'default_male.wav')
        $hasFemale = Test-Path -LiteralPath (Join-Path $refsDir 'default_female.wav')
        if ($refs.Count -eq 0) {
            Write-Warn 'audiocpp text-to-speech clones a voice from a recording, and VoiceCity.refs holds none: NPCs would have no voice to speak with'
            Add-Next 'Give the NPCs a voice: scripts\install-default-voices.ps1 -Male a.wav -MaleText "..." -Female b.wav -FemaleText "..." (docs/voice.md), or use tts_provider=openai with named voices.'
        } else {
            Write-Ok "$($refs.Count) reference voice(s) in VoiceCity.refs"
            if (-not $hasMale -or -not $hasFemale) { Write-Warn 'default_male.wav / default_female.wav are missing: a voice without a reference of its own has nothing to fall back on'; Add-Next 'Add default_male / default_female references: scripts\install-default-voices.ps1.' }
        }
    } elseif ($ttsOn) {
        $m = $voice['tts_voice_male']; $f = $voice['tts_voice_female']
        if (-not $m -and -not $f) { Write-Info "tts_provider=$ttsProvider with no tts_voice_male/female: the plugin uses the names onyx and nova" }
        else { Write-Ok "named voices: male '$m', female '$f'" }
    }
}

# ---------------------------------------------------------------------------
Write-Section '4. Data made from your own game (optional, never shared)'
$data = @(
    @('VoiceCity.voices.txt',    'which voice a pedestrian has: without it NPCs have no real voice identity (no cloning of their own voice, no persona per voice)'),
    @('VoiceCity.lines.txt',     'subtitles of the game''s recorded lines'),
    @('VoiceCity.personas.txt',  'a persona per voice (without it each pedestrian gets an invented persona)'),
    @('VoiceCity.names.txt',     'names of speech contexts in the log'),
    @('VoiceCity.pednames.txt',  'ped model names: age and trade of a pedestrian from its model'),
    @('VoiceCity.streets.txt',   'street names in the scene description'),
    @('VoiceCity.places.txt',    'what an interior is (a bar, a bank...)')
)
$have = 0
foreach ($d in $data) {
    $p = Join-Path $ModsDir $d[0]
    if (Test-Path -LiteralPath $p) { Write-Ok "$($d[0])"; $have++ } else { Write-Info "$($d[0]) - missing: $($d[1])" }
}
$refCount = 0
if (Test-Path -LiteralPath $refsDir) { $refCount = @(Get-ChildItem -LiteralPath $refsDir -Filter *.wav -ErrorAction SilentlyContinue).Count }
$hasVoices = Test-Path -LiteralPath (Join-Path $ModsDir 'VoiceCity.voices.txt')
$level3 = $hasVoices -and $refCount -gt 20

# ---------------------------------------------------------------------------
Write-Section 'Where you are'
$level = 0
if ($level1) { $level = 1 }
if ($level1 -and $level2) { $level = 2 }
if ($level -ge 2 -and $level3) { $level = 3 }
$names = @('not working yet', 'level 1 - Basic: the model answers in free words shown as subtitles (invented personas, no voice server)',
           'level 2 - Voice: + the free words are spoken, in one generic male and one generic female voice',
           'level 3 - Full: + the data from your own game (each NPC in its own cloned voice, real names and streets)')
Write-Host "  $($names[$level])" -ForegroundColor White
if ($level -eq 2) { Add-Next 'Optional: the data from your own game for per-NPC voices and personas (tools/build-data/README.md).' }
if ($script:Next.Count -gt 0) {
    Write-Host ''
    Write-Host '  Next:' -ForegroundColor Cyan
    $i = 1
    foreach ($n in $script:Next) { Write-Host "   $i. $n"; $i++ }
}
Write-Host ''
if ($script:Problems -gt 0) { exit 1 } else { exit 0 }
