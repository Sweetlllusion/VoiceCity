# Starts a local language model for Voice City: llama.cpp's llama-server on 127.0.0.1 (this PC only, no web page).
#
# Everything specific to your PC is in voice-city.config.json ("llm": exe, model, port, args; see
# voice-city.config.example.json and docs/language-models.md). It takes requests only with an API key: the first
# run makes a random key and writes it as api_key= in VoiceCity.llm.ini, where the mod reads it; the server gets it
# from its environment (LLAMA_API_KEY), not from the command line. --cors-origins localhost also turns away
# requests that web pages send. It runs below normal priority, so the game keeps the CPU first.
#
# Stop it with Ctrl+C or by closing the window.
# Usage: start-llm-server.ps1 [-Port 8089] [-NewKey]
param([int] $Port = 0, [switch] $NewKey)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$config = Get-VoiceCityConfig

$exe = [string] (Get-ConfigValue $config 'llm' 'exe' '')
$model = [string] (Get-ConfigValue $config 'llm' 'model' '')
if ($Port -le 0) { $Port = [int] (Get-ConfigValue $config 'llm' 'port' 8089) }
if (-not $exe -or -not $model) {
    Write-Host 'Set "llm.exe" (llama-server.exe) and "llm.model" (a .gguf file) in voice-city.config.json: see docs/language-models.md.'
    Read-Host 'Enter to close' | Out-Null
    exit 1
}
if (-not (Test-Path -LiteralPath $exe)) { Write-Host "No $exe"; Read-Host 'Enter to close' | Out-Null; exit 1 }
if (-not (Test-Path -LiteralPath $model)) { Write-Host "No model file at $model"; Read-Host 'Enter to close' | Out-Null; exit 1 }

$ini = Join-Path (Get-ModsDir $config) 'VoiceCity.llm.ini'

# The API key: the one in VoiceCity.llm.ini, or a new one written there.
$lines = @()
if (Test-Path -LiteralPath $ini) { $lines = @(Get-Content -LiteralPath $ini) }
$key = $null
foreach ($l in $lines) {
    if ($l -match '^\s*api_key\s*=\s*([0-9a-f]{32,})\s*$') { $key = $Matches[1] }
}
if ($NewKey -or -not $key) {
    $key = New-RandomKey
    if ($lines.Count -eq 0) {
        # The mod writes this file at its first start; before that, the same defaults.
        $lines = @('# Voice City''s language model. provider= picks who answers:',
                   '#   llama      this PC''s llama-server, the default, at http://127.0.0.1:8089/v1',
                   '#   ollama, lmstudio, openai, deepseek, openrouter, claude, groq, mistral, custom',
                   '# A hosted provider needs api_key=. model= and base_url= override the provider''s own.',
                   '# enabled=0 keeps the scripted dialogue; the 8 key turns the model on and off in the game.',
                   'enabled=1', 'provider=llama', 'model=', 'base_url=',
                   '# llama-server''s key: start-llm-server.ps1 makes one and writes it here.', 'api_key=',
                   '# A request''s longest wait, and how long an NPC waits for the model once you stop speaking (ms).',
                   'timeout_ms=20000', 'wait_ms=3000',
                   '# Sampling.', 'temperature=0.7', 'top_p=0.8', 'top_k=20', 'presence_penalty=0', 'max_tokens=160')
    }
    $at = -1
    for ($i = 0; $i -lt $lines.Count; $i++) { if ($lines[$i] -match '^\s*api_key\s*=') { $at = $i } }
    $kept = @($lines)
    if ($at -ge 0) { $kept[$at] = "api_key=$key" } else { $kept += "api_key=$key" }
    New-Item -ItemType Directory -Force (Split-Path $ini) | Out-Null
    [IO.File]::WriteAllLines($ini, [string[]] $kept, (New-Object Text.UTF8Encoding($false)))
    Write-Host "A new API key is in $ini (restart the game, or the mod, to use it)."
}

# The server's own options: "llm.args" in the config replaces these. --reasoning off needs a recent llama.cpp
# (drop it, and set reasoning=off in VoiceCity.llm.ini, for an older one).
$extra = @('-ngl', '99', '-fa', 'on', '-c', '8192', '-np', '1', '--reasoning', 'off', '--no-webui', '--cors-origins', 'localhost')
$fromConfig = Get-ConfigValue $config 'llm' 'args'
if ($null -ne $fromConfig) { $extra = @($fromConfig | ForEach-Object { [string] $_ }) }
$argList = @('-m', $model) + $extra + @('--host', '127.0.0.1', '--port', "$Port")

Write-Host "llama-server: http://127.0.0.1:$Port ($($extra -join ' '))"
$env:LLAMA_API_KEY = $key
try {
    $p = Start-Process -FilePath $exe -ArgumentList $argList -NoNewWindow -PassThru
} finally {
    Remove-Item Env:LLAMA_API_KEY
}
$p.PriorityClass = 'BelowNormal'
$p.WaitForExit()
