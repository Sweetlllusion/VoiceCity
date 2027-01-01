# Starts the LuxTTS speech server (scripts/luxtts-server.py) for Voice City, on 127.0.0.1 port "luxtts.port" (8092).
# It is the second voice out: the omni model on audio.cpp (port 8090) stays the default, and the launcher's
# "voice engine" choice (omni or lux) decides which one the mod talks to. Speech-to-text stays on audio.cpp either way.
#
# Set "luxtts" in voice-city.config.json (see voice-city.config.example.json and docs/voice.md, "LuxTTS"):
#   python      the Python that has LuxTTS's requirements installed (a venv is best)
#   src         the LuxTTS source folder (the git clone; it holds zipvoice/)
#   port        8092
#   device      cuda (or cpu)
#   defaultRef  optional: a reference wav for the mod's warm-up request (any game voice, or a short clip of your own)
#   caBundle    optional: a certificate file (PEM) for the first model download from Hugging Face, when HTTPS is
#               inspected by an antivirus or proxy whose certificate Python does not trust. Not needed otherwise.
#
# Usage: start-luxtts-server.ps1 [-Port 8092]
param([int] $Port = 0)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$config = Get-VoiceCityConfig

$python = [string] (Get-ConfigValue $config 'luxtts' 'python' '')
$src = [string] (Get-ConfigValue $config 'luxtts' 'src' '')
$device = [string] (Get-ConfigValue $config 'luxtts' 'device' 'cuda')
$defaultRef = [string] (Get-ConfigValue $config 'luxtts' 'defaultRef' '')
$caBundle = [string] (Get-ConfigValue $config 'luxtts' 'caBundle' '')
if ($Port -le 0) { $Port = [int] (Get-ConfigValue $config 'luxtts' 'port' 8092) }
if (-not $python -or -not $src) {
    Write-Host 'Set "luxtts.python" and "luxtts.src" in voice-city.config.json: see docs/voice.md, "LuxTTS".'
    Read-Host 'Enter to close' | Out-Null
    exit 1
}
if (-not (Test-Path -LiteralPath $python)) { Write-Host "No Python at $python"; Read-Host 'Enter to close' | Out-Null; exit 1 }
if (-not (Test-Path -LiteralPath (Join-Path $src 'zipvoice'))) { Write-Host "No zipvoice folder in $src (the LuxTTS source)"; Read-Host 'Enter to close' | Out-Null; exit 1 }

# Already listening? Then it is running: nothing to start.
$already = $false
try {
    $r = Invoke-WebRequest -Uri "http://127.0.0.1:$Port/health" -UseBasicParsing -TimeoutSec 2
    if ($r.StatusCode -eq 200) { $already = $true }
} catch { }
if ($already) { Write-Host "LuxTTS already answers on port $Port."; exit 0 }

$script = Join-Path $PSScriptRoot 'luxtts-server.py'
$argList = @('-I', $script, '--src', $src, '--port', "$Port", '--device', $device)
if ($defaultRef) { $argList += @('--default-ref', $defaultRef) }
Write-Host "LuxTTS: http://127.0.0.1:$Port (loading the model, this takes about 20 seconds the first time)"
if ($caBundle) {
    if (-not (Test-Path -LiteralPath $caBundle)) { Write-Host "No certificate file at $caBundle (luxtts.caBundle)"; Read-Host 'Enter to close' | Out-Null; exit 1 }
    foreach ($v in 'REQUESTS_CA_BUNDLE', 'SSL_CERT_FILE', 'CURL_CA_BUNDLE') { Set-Item -Path "Env:$v" -Value $caBundle }
}
try { $p = Start-Process -FilePath $python -ArgumentList $argList -WorkingDirectory $PSScriptRoot -NoNewWindow -PassThru }
finally { if ($caBundle) { foreach ($v in 'REQUESTS_CA_BUNDLE', 'SSL_CERT_FILE', 'CURL_CA_BUNDLE') { Remove-Item "Env:$v" -ErrorAction SilentlyContinue } } }
$p.PriorityClass = 'BelowNormal'

# Wait for the model to load (the server answers /health once it is ready).
$deadline = (Get-Date).AddSeconds(240)
while ((Get-Date) -lt $deadline) {
    if ($p.HasExited) { Write-Host "The LuxTTS server stopped (exit $($p.ExitCode)). Run it by hand to see why: $python -I $script --src $src"; Read-Host 'Enter to close' | Out-Null; exit 1 }
    try {
        $r = Invoke-WebRequest -Uri "http://127.0.0.1:$Port/health" -UseBasicParsing -TimeoutSec 2
        if ($r.StatusCode -eq 200) { Write-Host 'LuxTTS is ready.'; $p.WaitForExit(); exit $p.ExitCode }
    } catch { }
    Start-Sleep -Milliseconds 1000
}
Write-Host 'LuxTTS did not answer in 4 minutes.'
Read-Host 'Enter to close' | Out-Null
exit 1
