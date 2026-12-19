# Shared with tools/lc_paths.py. The sibling is never part of the source checkout.
$ProjectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$LocalRoot = $ProjectRoot + '.local'
$BuildDir = Join-Path $LocalRoot 'build'
$ConfigFile = Join-Path $LocalRoot 'paths.json'
$Paths = if (Test-Path -LiteralPath $ConfigFile -PathType Leaf) {
    Get-Content -LiteralPath $ConfigFile -Raw -Encoding UTF8 | ConvertFrom-Json
} else { [pscustomobject]@{} }
