# Shared by the Vice Versa scripts (dot-source it: . "$PSScriptRoot\common.ps1").
# Reads vice-versa.config.json (repository root, or the file named by $env:VICEVERSA_CONFIG): the one place your own paths live.

$script:RepoRoot = Split-Path -Parent $PSScriptRoot

function Get-ViceVersaConfig {
    $file = $env:VICEVERSA_CONFIG
    if (-not $file) { $file = Join-Path $script:RepoRoot 'vice-versa.config.json' }
    if (-not (Test-Path -LiteralPath $file)) { return [pscustomobject]@{} }
    try {
        return ([IO.File]::ReadAllText($file) | ConvertFrom-Json)
    } catch {
        throw "$file is not valid JSON: $($_.Exception.Message)"
    }
}

# One value of a config section, or $Default: Get-ConfigValue $cfg 'llm' 'exe'
function Get-ConfigValue($Config, [string] $Section, [string] $Name, $Default = $null) {
    if ($null -eq $Config) { return $Default }
    $s = $Config.PSObject.Properties[$Section]
    if ($null -eq $s -or $null -eq $s.Value) { return $Default }
    $p = $s.Value.PSObject.Properties[$Name]
    if ($null -eq $p -or $null -eq $p.Value -or "$($p.Value)" -eq '') { return $Default }
    return $p.Value
}

# The mods folder (where ViceHook loads plugins and where Vice Versa keeps its files):
# $env:VICEVERSA_MODS, then "modsDir" in the config, then the first loader folder that exists.
function Get-ModsDir($Config) {
    if ($env:VICEVERSA_MODS) { return $env:VICEVERSA_MODS }
    $fromConfig = $null
    if ($Config -and $Config.PSObject.Properties['modsDir']) { $fromConfig = [string] $Config.modsDir }
    if ($fromConfig) { return $fromConfig }
    $candidates = foreach ($n in 'larp', 'victory', 'darner') { Join-Path $env:LOCALAPPDATA "$n\mods" }
    foreach ($c in $candidates) { if (Test-Path -LiteralPath $c) { return $c } }
    return @($candidates)[0]
}

function New-RandomKey {
    $bytes = New-Object byte[] 32
    $rng = [Security.Cryptography.RandomNumberGenerator]::Create()
    $rng.GetBytes($bytes)
    $rng.Dispose()
    return (-join ($bytes | ForEach-Object { $_.ToString('x2') }))
}
