param([Parameter(Mandatory)][string]$Runner,[Parameter(Mandatory)][string]$Game,
      [Parameter(Mandatory)][string]$Pack,[Parameter(Mandatory)][string]$BuildDir)
$ErrorActionPreference='Stop'
$exe=Join-Path $BuildDir 'LeonidaInstaller.exe'
$root=Join-Path $BuildDir ('installer-test-'+[guid]::NewGuid().ToString('N'))
$bin="$root/旧 安装/bin"
$mod="$bin/plugins/LeonidaCue"
$asi="$bin/plugins/LeonidaAudioBridge.asi"
function Invoke-Fixture([int]$Expected,[string]$Action,[string]$Zip=''){
    $options=@('--target',"$root/旧 安装",$Action)
    if($Zip){$options+='--pack',$Zip}
    $log=& $exe @options 2>&1
    if($LASTEXITCODE -ne $Expected){throw "$Action exit $LASTEXITCODE expected $Expected $log"}
    $script:result=$log -join ' '
}
function Assert-Fixture([bool]$Ok,[string]$Label){
    if(!$Ok){throw "Failed $Label $script:result"}
    Write-Output "PASS installer $Label"
}
try{
    New-Item -ItemType Directory -Path $mod,"$bin/profiles","$bin/scripts"|Out-Null
    foreach($file in 'vise_core.dll','profiles/1.0.2.1.json','profiles/natives.1.0.2.1.json'){
        Copy-Item -LiteralPath "$Runner/$file" -Destination "$bin/$file"
    }
    Set-Content -LiteralPath "$root/旧 安装/game-dir.txt" -Value @($Game,'ignored') -Encoding utf8BOM
    Set-Content -LiteralPath "$bin/larp.exe" -Value 'fixture'
    Invoke-Fixture 1 '--install'
    Assert-Fixture ($result.Contains('VISE') -and !(Test-Path -LiteralPath "$bin/.leonida-install")) 'missing VISE, no writes'
    Copy-Item -LiteralPath "$Runner/plugins/vise-luau.asi" -Destination "$bin/plugins/vise-luau.asi"
    Set-Content -LiteralPath "$mod/LeonidaCue.ini" -Value @('[LeonidaCue]','TestMode=1','UserKey=保留') -Encoding utf8BOM
    Set-Content -LiteralPath "$mod/Display.ini" -Value @('[Display]','NPC=Custom','NPCX=34')
    Set-Content -LiteralPath "$mod/catalog.bin" -Value 'fixture-cache'
    Set-Content -LiteralPath "$mod/LeonidaCatalog.exe" -Value 'old'
    Set-Content -LiteralPath "$bin/scripts/other.luau" -Value 'other'
    Set-Content -LiteralPath $asi -Value 'old'
    $protected=@("$mod/LeonidaCue.ini","$mod/Display.ini","$mod/catalog.bin","$bin/scripts/other.luau")
    $hashes=(Get-FileHash -LiteralPath $protected).Hash
    Invoke-Fixture 1 '--install' $asi
    Assert-Fixture (!(Test-Path -LiteralPath "$bin/.leonida-install")) 'bad explicit ZIP rejected'
    Copy-Item -LiteralPath $Pack -Destination "$mod/pack.zh-Hans.zip"
    Invoke-Fixture 0 '--verify'
    Assert-Fixture ($result.Contains('LARP') -and !(Test-Path -LiteralPath "$bin/.leonida-install")) 'LARP root, first line, dry run'
    $locked=[IO.File]::Open($asi,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try{Invoke-Fixture 1 '--install'}finally{$locked.Dispose()}
    Assert-Fixture ($result.Contains('已自动恢复') -and (Get-Content "$mod/LeonidaCatalog.exe") -eq 'old' -and !(Test-Path -LiteralPath "$bin/scripts/diagnostic.luau")) 'mid-commit lock and automatic recovery'
    Invoke-Fixture 0 '--install'
    Assert-Fixture ((Test-Path "$mod/LICENSE.txt") -and (Test-Path "$mod/THIRD_PARTY_NOTICES.md")) 'license notices installed'
    $latest="$bin/.leonida-install/latest"
    $point=Get-Content -LiteralPath $latest -Raw
    Invoke-Fixture 0 '--install'
    Assert-Fixture ((Get-Content -LiteralPath $latest -Raw) -eq $point -and !(Compare-Object $hashes (Get-FileHash -LiteralPath $protected).Hash)) 'upgrade and repeated install preserve old settings and cache'
    $bak="$bin/.leonida-install/$point/3.bak"
    $bytes=[IO.File]::ReadAllBytes($bak)
    Set-Content -LiteralPath $bak -Value 'bad backup'
    Invoke-Fixture 1 '--rollback'
    Assert-Fixture ((Get-FileHash -LiteralPath $asi).Hash -eq (Get-FileHash -LiteralPath "$BuildDir/LeonidaAudioBridge.asi").Hash) 'corrupt backup blocked'
    [IO.File]::WriteAllBytes($bak,$bytes)
    Invoke-Fixture 0 '--rollback'
    Assert-Fixture ((Get-Content $asi) -eq 'old' -and !(Test-Path -LiteralPath "$bin/scripts/diagnostic.luau") -and (Test-Path "$mod/pack.zh-Hans.zip")) 'explicit rollback'
    Rename-Item -LiteralPath "$bin/larp.exe" -NewName 'vodka.exe'
    @{paths=@{gameDir=$Game}}|ConvertTo-Json|Set-Content -LiteralPath "$bin/launcher-config.json" -Encoding utf8
    Invoke-Fixture 0 '--verify'
    Assert-Fixture ($result.Contains('VODKA')) 'VODKA config'
    Set-Content -LiteralPath "$bin/larp.exe" -Value 'fixture'
    Invoke-Fixture 1 '--install'
    Assert-Fixture ((Get-Content $asi) -eq 'old') 'ambiguous runner refused'
}finally{
    $dir=Get-Item -LiteralPath $root -ErrorAction SilentlyContinue
    if($dir -and $dir.Parent.FullName -eq (Resolve-Path -LiteralPath $BuildDir).Path -and
       $dir.Name -match '^installer-test-[a-f0-9]{32}$' -and !($dir.Attributes -band [IO.FileAttributes]::ReparsePoint)){
        Remove-Item -LiteralPath $dir.FullName -Recurse -Force
    }
}
