# Generate the test index with the same executable and directory layout as the Mod.
param([string]$Pack)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/paths.ps1"
if (!$Pack) { $Pack=$Paths.pack }
if (!$Pack -and $Paths.app) { $Pack=Join-Path $Paths.app 'plugins/LeonidaCue/pack.zh-Hans.zip' }
if (!$Pack -or !(Test-Path -LiteralPath $Pack -PathType Leaf)) { throw 'Specify -Pack with the original pack.zh-Hans.zip.' }
$game=$Paths.game
if (!$game -and $Paths.app) {
    if(Test-Path -LiteralPath "$($Paths.app)/larp.exe"){
        $game=Get-Content -LiteralPath "$($Paths.app)/../game-dir.txt" -TotalCount 1 -Encoding UTF8
    }else{
        $game=(Get-Content -LiteralPath "$($Paths.app)/launcher-config.json" -Raw -Encoding UTF8 | ConvertFrom-Json).paths.gameDir
    }
}
if (!$game -or !(Test-Path -LiteralPath "$game/audio.rpf" -PathType Leaf)) { throw 'Set game or app in paths.json.' }
$game=(Resolve-Path -LiteralPath $game).Path
& "$PSScriptRoot/helper.ps1"
$stage=Join-Path $BuildDir 'catalog-test/app'
$plugin=Join-Path $stage 'plugins/LeonidaCue'
New-Item -ItemType Directory -Force -Path $plugin | Out-Null
@{paths=@{gameDir=$game}} | ConvertTo-Json | Set-Content -LiteralPath "$stage/launcher-config.json" -Encoding utf8
Copy-Item -LiteralPath "$BuildDir/LeonidaCatalog.exe" -Destination $plugin -Force
Copy-Item -LiteralPath $Pack -Destination "$plugin/pack.zh-Hans.zip" -Force
& "$plugin/LeonidaCatalog.exe"
if ($LASTEXITCODE -ne 0) { throw "Catalog generation failed (exit $LASTEXITCODE). Check the game and the subtitle pack." }
$stamp=Get-Content -LiteralPath "$plugin/catalog.version" -Raw
if (($stamp.Split(' '))[-1] -ne (Get-FileHash -LiteralPath "$plugin/catalog.bin").Hash) { throw 'Catalog integrity check failed' }
foreach ($file in 'catalog.bin','catalog.version') {
    $tmp=Join-Path $BuildDir "$file.tmp-$([guid]::NewGuid())"
    Copy-Item -LiteralPath "$plugin/$file" -Destination $tmp
    Move-Item -LiteralPath $tmp -Destination "$BuildDir/$file" -Force
}
Write-Output "Verified test index in $BuildDir"
