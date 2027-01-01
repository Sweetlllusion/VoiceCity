<#
.SYNOPSIS
    Gives every NPC a voice to clone when you have no recordings of the game's own voices.

.DESCRIPTION
    audio.cpp-style cloning text-to-speech needs a few seconds of a voice to clone. The game's own voices cannot ship with this
    project, so the plugin falls back to two reference voices named default_male and default_female in VoiceCity.refs. This script
    checks two recordings and installs them under those names (plus the words said in each, which cloning needs).

    Use recordings you have the right to clone: your own voice, a friend who agreed, or a clip whose license allows it. Do not
    clone a real person without their consent.

    A good clip: 6 to 15 seconds of one person speaking clearly, no music, no noise, no long silences; 16-bit PCM WAV, mono or
    stereo, under 5 MB (the plugin ignores a larger one). The text must be exactly what is said.

.PARAMETER Male
    A WAV file for the male default voice.
.PARAMETER MaleText
    The words said in that clip (or the path of a .txt file that holds them).
.PARAMETER Female
    A WAV file for the female default voice.
.PARAMETER FemaleText
    The words said in that clip (or a .txt path).
.PARAMETER ModsDir
    The mods folder (default: voice-city.config.json, then the first of larp, victory, darner).

.EXAMPLE
    .\install-default-voices.ps1 -Male .\me.wav -MaleText "The quick brown fox jumps over the lazy dog near the old harbour." -Female .\friend.wav -FemaleText .\friend.txt
#>
[CmdletBinding()]
param(
    [string] $Male, [string] $MaleText,
    [string] $Female, [string] $FemaleText,
    [string] $ModsDir
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
if (-not $ModsDir) { $ModsDir = Get-ModsDir (Get-VoiceCityConfig) }
if (-not $Male -and -not $Female) { Get-Help $MyInvocation.MyCommand.Path -Full | Out-String | Write-Host; exit 1 }

# A WAV's format and length from its header (RIFF chunks), without reading it all into a decoder.
function Read-WavInfo([string] $Path) {
    $b = [IO.File]::ReadAllBytes($Path)
    if ($b.Length -lt 44 -or [Text.Encoding]::ASCII.GetString($b, 0, 4) -ne 'RIFF' -or [Text.Encoding]::ASCII.GetString($b, 8, 4) -ne 'WAVE') { throw 'not a WAV file (RIFF/WAVE header missing)' }
    $pos = 12; $fmt = $null; $dataBytes = -1
    while ($pos + 8 -le $b.Length) {
        $id = [Text.Encoding]::ASCII.GetString($b, $pos, 4); $size = [BitConverter]::ToUInt32($b, $pos + 4)
        if ($id -eq 'fmt ') {
            $fmt = @{ Tag = [BitConverter]::ToUInt16($b, $pos + 8); Channels = [BitConverter]::ToUInt16($b, $pos + 10)
                      Rate = [BitConverter]::ToUInt32($b, $pos + 12); Bits = [BitConverter]::ToUInt16($b, $pos + 22) }
        } elseif ($id -eq 'data') { $dataBytes = [Math]::Min([int64] $size, [int64] ($b.Length - $pos - 8)); break }
        $pos += 8 + $size + ($size % 2)
    }
    if (-not $fmt -or $dataBytes -lt 0) { throw 'WAV has no fmt or data chunk' }
    $bytesPerSec = $fmt.Rate * $fmt.Channels * ($fmt.Bits / 8)
    return @{ Tag = $fmt.Tag; Channels = $fmt.Channels; Rate = $fmt.Rate; Bits = $fmt.Bits; Seconds = [Math]::Round($dataBytes / $bytesPerSec, 1); Size = $b.Length }
}

function Install-One([string] $Name, [string] $Wav, [string] $Text) {
    if (-not $Wav) { return }
    if (-not (Test-Path -LiteralPath $Wav)) { throw "$Name`: no file at $Wav" }
    if (-not $Text) { throw "$Name`: give the words said in the clip (-MaleText or -FemaleText), cloning needs them" }
    if (Test-Path -LiteralPath $Text) { $Text = [IO.File]::ReadAllText($Text) }
    $Text = ($Text -replace '[\r\n]+', ' ').Trim()
    if ($Text.Length -lt 10) { throw "$Name`: the text is too short to be what a clip of several seconds says" }
    $info = Read-WavInfo $Wav
    if ($info.Tag -ne 1 -and $info.Tag -ne 65534) { throw "$Name`: the WAV must be uncompressed PCM (format tag $($info.Tag) found)" }
    if ($info.Bits -ne 16) { Write-Host "  note: $Name is $($info.Bits)-bit; 16-bit is what was tested" -ForegroundColor Yellow }
    if ($info.Size -ge 5MB) { throw "$Name`: the file is $([int] ($info.Size / 1MB)) MB; the plugin ignores a reference over 5 MB: shorten it or make it mono 24 kHz" }
    if ($info.Seconds -lt 3) { throw "$Name`: only $($info.Seconds) s of audio: use 6 to 15 s" }
    if ($info.Seconds -gt 20) { Write-Host "  note: $Name lasts $($info.Seconds) s; 6 to 15 s clones just as well and is faster" -ForegroundColor Yellow }
    $words = ($Text -split '\s+').Count
    if ($words / $info.Seconds -gt 5 -or $words / $info.Seconds -lt 0.8) { Write-Host "  note: $words words in $($info.Seconds) s looks off: is the text exactly what is said?" -ForegroundColor Yellow }
    $dir = Join-Path $ModsDir 'VoiceCity.refs'
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    Copy-Item -LiteralPath $Wav -Destination (Join-Path $dir "$Name.wav") -Force
    [IO.File]::WriteAllText((Join-Path $dir "$Name.txt"), $Text, (New-Object Text.UTF8Encoding($false)))
    Write-Host "  installed $Name ($($info.Seconds) s, $($info.Rate) Hz, $($info.Channels) channel(s)) in $dir" -ForegroundColor Green
}

try {
    Install-One 'default_male' $Male $MaleText
    Install-One 'default_female' $Female $FemaleText
} catch { Write-Host "  $($_.Exception.Message)" -ForegroundColor Red; exit 1 }
Write-Host ''
Write-Host '  Restart the voice server so it rebuilds its voice library (scripts\start-voice-server.ps1 does it at each start).'
