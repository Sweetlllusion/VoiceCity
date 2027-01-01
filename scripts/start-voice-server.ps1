# Starts a local voice server for Voice City: audio.cpp's audiocpp_server on 127.0.0.1 (this PC only), with the
# speech-to-text and text-to-speech models listed under "voice.models" in voice-city.config.json (see
# voice-city.config.example.json and docs/voice.md). Models load on first use and stay loaded.
#
# Any other server that speaks the same protocol works too (docs/voice.md): then you do not need this script,
# only the base_url and models in VoiceCity.voice.ini. Stock audio.cpp has no authentication, which is acceptable
# on 127.0.0.1; the key written here is sent as `Authorization: Bearer <key>` to servers that check one
# (a patched audio.cpp, or a proxy), through the environment variable named by "voice.keyEnv"
# (default AUDIOCPP_API_KEY), never on the command line.
#
# The voice library: VoiceCity.refs holds a reference recording per voice (<voice name>.wav, its words in the .txt
# beside it, see docs/voice.md); the server wants those words in one file, prompt_text ("<name>|<words>" per line),
# which is made here. A request then names the voice instead of carrying a megabyte of recording.
#
# -BindHost: the address to listen on (default 127.0.0.1, this PC only). To run the voice server on another PC of yours
# (the game and a GPU model compete for one graphics card: docs/voice.md, "Latency"), start it there with -BindHost set to
# that PC's address on a network you trust, and point base_url in VoiceCity.voice.ini at it. Stock audio.cpp does not check
# a key: reach it over a VPN (Tailscale, WireGuard) or an authenticating proxy, never an open network or the internet.
#
# Usage: start-voice-server.ps1 [-Port 8090] [-Threads 8] [-NewKey] [-SttOnly] [-BindHost 127.0.0.1]
param([int] $Port = 0, [int] $Threads = 8, [switch] $NewKey, [switch] $SttOnly, [string] $BindHost = '127.0.0.1')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$config = Get-VoiceCityConfig

$exe = [string] (Get-ConfigValue $config 'voice' 'exe' '')
if ($Port -le 0) { $Port = [int] (Get-ConfigValue $config 'voice' 'port' 8090) }
if (-not $exe) {
    Write-Host 'Set "voice.exe" (audiocpp_server.exe) and "voice.models" in voice-city.config.json: see docs/voice.md.'
    Read-Host 'Enter to close' | Out-Null
    exit 1
}
if (-not (Test-Path -LiteralPath $exe)) { Write-Host "No $exe"; Read-Host 'Enter to close' | Out-Null; exit 1 }

$modsDir = Get-ModsDir $config
$ini = Join-Path $modsDir 'VoiceCity.voice.ini'
$keyEnv = [string] (Get-ConfigValue $config 'voice' 'keyEnv' 'AUDIOCPP_API_KEY')
$backend = [string] (Get-ConfigValue $config 'voice' 'backend' 'cuda')

$lines = @()
if (Test-Path -LiteralPath $ini) { $lines = @(Get-Content -LiteralPath $ini) }
$key = $null
foreach ($l in $lines) { if ($l -match '^\s*api_key\s*=\s*([0-9a-f]{32,})\s*$') { $key = $Matches[1] } }
if ($NewKey -or -not $key) {
    $key = New-RandomKey
    $kept = @($lines | Where-Object { $_ -notmatch '^\s*api_key\s*=' })
    if ($kept.Count -eq 0) {
        $kept = @('# Voice City voice: speech-to-text and text-to-speech (start-voice-server.ps1 makes the key).',
                  'enabled=1', "base_url=http://127.0.0.1:$Port", 'tts_model=omni', 'stt_model=stt')
    }
    $kept += "api_key=$key"
    New-Item -ItemType Directory -Force (Split-Path $ini) | Out-Null
    [IO.File]::WriteAllLines($ini, [string[]] $kept, (New-Object Text.UTF8Encoding($false)))
    Write-Host "A new API key is in $ini."
}

# The models: each one is { id, family, path, task, mode }. id is what VoiceCity.voice.ini names in stt_model / tts_model.
$models = @()
foreach ($m in @(Get-ConfigValue $config 'voice' 'models' @())) {
    if ($SttOnly -and $m.task -ne 'asr') { continue }
    if (-not (Test-Path -LiteralPath $m.path)) { Write-Host "No model file at $($m.path) (id $($m.id))"; Read-Host 'Enter to close' | Out-Null; exit 1 }
    $models += [ordered]@{ id = [string] $m.id; family = [string] $m.family; path = [string] $m.path; task = [string] $m.task; mode = [string] $m.mode }
}
if ($models.Count -eq 0) {
    Write-Host 'No "voice.models" in voice-city.config.json: see voice-city.config.example.json and docs/voice.md.'
    Read-Host 'Enter to close' | Out-Null
    exit 1
}

$refs = Join-Path $modsDir 'VoiceCity.refs'
$voiceDir = $null
if (Test-Path -LiteralPath $refs) {
    $rows = foreach ($w in Get-ChildItem -LiteralPath $refs -Filter *.wav) {
        $t = Join-Path $refs ($w.BaseName + '.txt')
        if (Test-Path -LiteralPath $t) { '{0}|{1}' -f $w.BaseName, ((Get-Content -LiteralPath $t -Raw) -replace '[\r\n|]+', ' ').Trim() }
    }
    if ($rows) {
        [IO.File]::WriteAllLines((Join-Path $refs 'prompt_text'), [string[]] @($rows), (New-Object Text.UTF8Encoding($false)))
        $voiceDir = $refs
        Write-Host "voice library: $(@($rows).Count) voices in $refs"
    }
}

$server = [ordered]@{ host = $BindHost; port = $Port; backend = $backend; device = 0; threads = $Threads; lazy_load = $true
                      max_loaded_models = 0; idle_unload_ms = 0; models = $models }  # never unload: an idle unloader can cut a request that arrives as it runs
if ($voiceDir) { $server['voice_dir'] = $voiceDir }
$stateDir = Join-Path $env:LOCALAPPDATA 'VoiceCity'
New-Item -ItemType Directory -Force $stateDir | Out-Null
$serverConfig = Join-Path $stateDir "voice-server-$Port.json"
[IO.File]::WriteAllText($serverConfig, ($server | ConvertTo-Json -Depth 6), (New-Object Text.UTF8Encoding($false)))

Write-Host "audiocpp_server: http://${BindHost}:$Port ($($models.Count) models, lazy)"
if ($BindHost -notin @('127.0.0.1', 'localhost', '::1')) {
    Write-Host "WARNING: listening on $BindHost, not only on this PC. Anyone who can reach port $Port can use this server (stock audio.cpp checks no key): use a VPN or a proxy that checks the key." -ForegroundColor Yellow
}
Set-Item -Path "Env:$keyEnv" -Value $key
try { $p = Start-Process -FilePath $exe -ArgumentList @('--config', $serverConfig) -NoNewWindow -PassThru -WorkingDirectory (Split-Path $exe) }
finally { Remove-Item "Env:$keyEnv" }
$p.PriorityClass = 'BelowNormal'
$p.WaitForExit()
