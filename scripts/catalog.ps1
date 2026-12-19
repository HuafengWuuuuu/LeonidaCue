# Build from the official release. GameSub supplies local mapping and role metadata.
param([switch]$WithAuditTables, [string]$Pack, [switch]$LegacyKits)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/paths.ps1"
if (!$Paths.gameSub -or !$Paths.game -or (!$Paths.translations -and !$Pack -and !$Paths.pack)) { throw "Configure game, gameSub and translations in $ConfigFile" }
foreach ($inputDir in $Paths.gameSub, $Paths.game) {
    if (!(Test-Path -LiteralPath $inputDir -PathType Container)) { throw "Missing input folder: $inputDir" }
}
if ($LegacyKits -and $Pack) { throw 'Choose one input format' }
if (!$LegacyKits) {
    if (!$Pack -and $Paths.pack) { $Pack = $Paths.pack }
    if (!$Pack) { $Pack = Join-Path $Paths.translations 'pack.zh-Hans.zip' }
    $Pack = (Resolve-Path -LiteralPath $Pack).Path
    python -B "$ProjectRoot/tools/upstream.py" $Pack
    if ($LASTEXITCODE) { throw 'Invalid release pack' }
}
function Invoke-LeonidaTool([string]$Name, [string[]]$Arguments = @()) {
    python -B "$ProjectRoot/tools/$Name.py" @Arguments
    if ($LASTEXITCODE) { throw "Failed to run $Name" }
}
if (!(Test-Path -LiteralPath "$LocalRoot/leonida.sqlite")) {
    Invoke-LeonidaTool 'convert' @($Paths.gameSub)
}
# The runtime index needs radio_track. Police/NPC packet audit tables are optional.
Invoke-LeonidaTool 'radio_map' @($Paths.gameSub)
if ($WithAuditTables) {
    Invoke-LeonidaTool 'police_map'
    Invoke-LeonidaTool 'speech_map' @($Paths.gameSub)
}
if ($LegacyKits) { Invoke-LeonidaTool 'build080' }
else { Invoke-LeonidaTool 'build080' @('--pack', $Pack) }
