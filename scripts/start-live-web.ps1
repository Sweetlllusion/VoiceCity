# The launcher's Live tab on your phone. Starts launcher/live-web.js (a read-only page of your conversation log, listening
# on 127.0.0.1 only) and, when Tailscale is installed, puts it on your tailnet over HTTPS with `tailscale serve`: your own
# devices only. Never `tailscale funnel`, which would put your conversations on the internet.
#
# Ctrl+C stops the page. The tailnet entry stays (the phone then gets an error page) until -Stop removes it.
# The launcher's Live tab does the same with its "On my phone" button; do not run both at once (one port).
#
# Usage: start-live-web.ps1 [-Port 8094] [-HttpsPort 8444] [-NoTailscale]
#        start-live-web.ps1 -Stop [-HttpsPort 8444]
param([int] $Port = 8094, [int] $HttpsPort = 8444, [switch] $NoTailscale, [switch] $Stop)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

$ts = $null
$cmd = Get-Command tailscale -ErrorAction SilentlyContinue
if ($cmd) { $ts = $cmd.Source }
elseif (Test-Path -LiteralPath (Join-Path $env:ProgramFiles 'Tailscale\tailscale.exe')) { $ts = Join-Path $env:ProgramFiles 'Tailscale\tailscale.exe' }

if ($Stop) {
    if (-not $ts) { Write-Host 'Tailscale is not installed: nothing to remove.'; exit 0 }
    & $ts serve "--https=$HttpsPort" off
    Write-Host "The tailnet entry on port $HttpsPort is removed."
    exit 0
}

$node = Get-Command node -ErrorAction SilentlyContinue
if (-not $node) { Write-Host 'Node.js is needed (node on PATH): https://nodejs.org'; exit 1 }

if ($NoTailscale -or -not $ts) {
    if (-not $NoTailscale) { Write-Host 'Tailscale is not installed: the page is on this PC only.' }
} else {
    # A reverse proxy from https://<this PC>.<tailnet>.ts.net:<HttpsPort> to the page; it runs inside Tailscale (--bg).
    & $ts serve --bg "--https=$HttpsPort" "http://127.0.0.1:$Port" | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "tailscale serve failed. HTTPS must be on for your tailnet: https://tailscale.com/kb/1153/enabling-https"
    } else {
        $name = ((& $ts status --json | ConvertFrom-Json).Self.DNSName).TrimEnd('.')
        Write-Host ''
        Write-Host "On your phone (with Tailscale on): https://${name}:$HttpsPort/" -ForegroundColor Cyan
        Write-Host ''
    }
}

& $node.Source (Join-Path $root 'launcher\live-web.js') --port $Port
