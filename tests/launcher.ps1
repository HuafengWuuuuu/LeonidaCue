param([Parameter(Mandatory)][string]$BuildDir, [string]$Catalog)
$ErrorActionPreference='Stop'
if(!$Catalog){$Catalog="$BuildDir/LeonidaCatalog.exe"}
$pack="$BuildDir/catalog-test/app/plugins/LeonidaCue/pack.zh-Hans.zip"
if(!(Test-Path -LiteralPath $pack)){throw 'Run scripts/catalog.ps1 first'}
$temp=Join-Path $BuildDir ("launcher-test-"+[guid]::NewGuid().ToString('N'))
$bin="$temp/runner/bin"
$plugin="$bin/plugins/LeonidaCue"
$game="$temp/游戏 路径"
$title="$game/game_scarlett_master.exe"
$ini="$plugin/LeonidaCue.ini"
$old=$env:LARP_GAME_DIR
function Assert-CatalogStatus([int]$Expected,[string]$Case,[string]$TitlePath=''){
    $arguments=if($TitlePath){'run',$TitlePath,$bin}else{'setup',$bin}
    $result=& "$BuildDir/test_subtitles.exe" @arguments
    if($LASTEXITCODE -ne $Expected -or $result -notcontains "setup status $Expected ready 0"){
        throw "$Case expected $Expected, got $LASTEXITCODE ($result)"
    }
    Write-Output "PASS $Case"
}
try {
    $env:LARP_GAME_DIR=$null
    New-Item -ItemType Directory -Path $plugin,$game | Out-Null
    Copy-Item -LiteralPath $Catalog -Destination "$plugin/LeonidaCatalog.exe"
    Assert-CatalogStatus 3 'missing pack'
    Set-Content -LiteralPath "$plugin/pack.zh-Hans.zip" -Value 'bad'
    Assert-CatalogStatus 5 'invalid pack'
    Copy-Item -LiteralPath $pack -Destination "$plugin/pack.zh-Hans.zip" -Force
    # Empty files distinguish successful path discovery (8) from missing input (6/7).
    New-Item -ItemType File -Path $title,"$game/audio.rpf","$bin/larp.exe" | Out-Null
    Assert-CatalogStatus 6 'no game configured'
    $env:LARP_GAME_DIR=$game
    Assert-CatalogStatus 8 'environment fallback'
    $env:LARP_GAME_DIR=$null
    Set-Content -LiteralPath "$temp/runner/game-dir.txt" -Encoding utf8BOM -Value @($game,'ignored')
    Assert-CatalogStatus 8 'LarpCity UTF-8 BOM first line'
    Assert-CatalogStatus 6 'explicit missing title overrides stale config' "$temp/missing/game_scarlett_master.exe"
    Set-Content -LiteralPath "$temp/runner/game-dir.txt" -Value 'invalid'
    Assert-CatalogStatus 8 'runner passes Unicode title path' $title
    Set-Content -LiteralPath $ini -Value @('[LeonidaCue]','GameDir=..\relative')
    Assert-CatalogStatus 7 'relative override rejected even with title' $title
    Set-Content -LiteralPath $ini -Value @('[LeonidaCue]',('GameDir = "'+$game+'/"')) -Encoding utf8
    Assert-CatalogStatus 8 'quoted manual game directory'
    Set-Content -LiteralPath $ini -Value @('[Other]','GameDir=bad','[LeonidaCue]','GameDir=')
    Remove-Item -LiteralPath "$bin/larp.exe"
    New-Item -ItemType File -Path "$bin/vodka.exe","$bin/vodka-portable.txt" | Out-Null
    Set-Content -LiteralPath "$bin/launcher-config.json" -Value '{'
    Assert-CatalogStatus 6 'malformed launcher JSON'
    @{paths=@{gameDir=$game}} | ConvertTo-Json | Set-Content -LiteralPath "$bin/launcher-config.json" -Encoding utf8
    Assert-CatalogStatus 8 'VODKA paths.gameDir and blank override'
    if(Test-Path -LiteralPath "$plugin/catalog.bin"){throw 'Invalid game produced a catalog'}
} finally {
    $env:LARP_GAME_DIR=$old
    $dir=Get-Item -LiteralPath $temp -ErrorAction SilentlyContinue
    if($dir -and $dir.Parent.FullName -eq (Resolve-Path -LiteralPath $BuildDir).Path -and
       $dir.Name -match '^launcher-test-[a-f0-9]{32}$' -and !($dir.Attributes -band [IO.FileAttributes]::ReparsePoint)){
        Remove-Item -LiteralPath $dir.FullName -Recurse -Force
    }
}
