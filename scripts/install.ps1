param([string]$app, [switch]$VerifyOnly)
. "$PSScriptRoot/paths.ps1"
if (!$app) { $app = $Paths.app }
if (!$app -or (!(Test-Path -LiteralPath "$app/vodka.exe" -PathType Leaf) -and
               !(Test-Path -LiteralPath "$app/larp.exe" -PathType Leaf))) {
    throw 'Specify -app <VODKA app or LARP bin directory> or set app in paths.json'
}
foreach($file in 'vise_core.dll','plugins/vise-luau.asi'){
    if(!(Test-Path -LiteralPath "$app/$file" -PathType Leaf)){throw "Missing VISE component: $file"}
}
$ErrorActionPreference='Stop'
function Assert-LeonidaStopped {
    if(Get-Process -Name vodka,larp -ErrorAction SilentlyContinue){throw 'Exit the game first'}
    foreach($p in Get-Process -Name vodka-launcher -ErrorAction SilentlyContinue){
        if($p.Modules | Where-Object ModuleName -eq 'LeonidaAudioBridge.asi'){throw 'Exit the launcher first'}
    }
}
Assert-LeonidaStopped
function Get-EnvironmentHashes {
    $names='vodka.exe','vodka-launcher.exe','launcher-config.json','bindings.ini','vise.ini','vise_core.dll','larp.exe','xinput1_4.dll'
    if(Test-Path -LiteralPath "$app/larp.exe"){$names+='..\game-dir.txt','..\options.ini','launch.ps1'}
    foreach($name in $names){
        $file=Join-Path $app $name
        if(Test-Path -LiteralPath $file -PathType Leaf){
            "$name $((Get-FileHash -LiteralPath $file).Hash)"
        }
    }
}
$before=Get-EnvironmentHashes
foreach($dir in 'plugins','scripts'){
    $folder=Get-Item -LiteralPath "$app\$dir"
    if($folder.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected link'}
}
$files=[ordered]@{
    "$BuildDir\LeonidaCatalog.exe"='plugins\LeonidaCue\LeonidaCatalog.exe'
    "$ProjectRoot\third_party\minhook\LICENSE.txt"='plugins\LeonidaCue\MinHook-LICENSE.txt'
    "$ProjectRoot\runtime\diagnostic.luau"='scripts\diagnostic.luau'
    "$BuildDir\LeonidaAudioBridge.asi"='plugins\LeonidaAudioBridge.asi'
}
if (!(Test-Path -LiteralPath "$app\plugins\LeonidaCue\LeonidaCue.ini")) {
    $files["$ProjectRoot\runtime\LeonidaCue.ini"]='plugins\LeonidaCue\LeonidaCue.ini'
}
foreach($src in $files.Keys){
    $null=Get-FileHash -LiteralPath $src
}
if ($VerifyOnly) {
    foreach ($src in $files.Keys) {
        $dst = Join-Path $app $files[$src]
        $status = if (!(Test-Path -LiteralPath $dst)) { 'Missing' }
                  elseif ((Get-FileHash -LiteralPath $dst).Hash -eq (Get-FileHash -LiteralPath $src).Hash) { 'Same' }
                  else { 'Would update' }
        Write-Output "$status $dst"
    }
    return
}
$folder=New-Item -ItemType Directory -Path "$app\plugins\LeonidaCue" -Force
if($folder.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected link'}
foreach($src in $files.Keys){
    $target=Join-Path $app $files[$src]
    if((Test-Path -LiteralPath $target) -and ((Get-Item -LiteralPath $target).Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Unexpected linked file'}
    if((Test-Path -LiteralPath $target -PathType Leaf) -and
       (Get-FileHash -LiteralPath $target).Hash -eq (Get-FileHash -LiteralPath $src).Hash){continue}
    $stage=$target+'.leonidacue-tmp'
    if(Test-Path -LiteralPath $stage){throw "Already staged: $stage"}
    Copy-Item -LiteralPath $src -Destination $stage
    $hash=(Get-FileHash -LiteralPath $src).Hash
    if((Get-FileHash -LiteralPath $stage).Hash -ne $hash){throw 'Staging failed'}
    Assert-LeonidaStopped
    Move-Item -LiteralPath $stage -Destination $target -Force
    if((Get-FileHash -LiteralPath $target).Hash -ne $hash){throw 'Hash mismatch'}
    Write-Output "$hash $target"
}
if(Compare-Object $before (Get-EnvironmentHashes)){throw 'Launcher or settings changed during installation'}
Write-Output 'PASS launcher and settings hashes unchanged'
