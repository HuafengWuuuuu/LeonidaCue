param([string]$app='E:\Game\vodka-win64-070-1816\app')
$ErrorActionPreference='Stop'
function Assert-LeonidaStopped {
    if(Get-Process -Name vodka -ErrorAction SilentlyContinue){throw 'Exit the game first'}
    foreach($p in Get-Process -Name vodka-launcher -ErrorAction SilentlyContinue){
        if($p.Modules | Where-Object ModuleName -eq 'LeonidaAudioBridge.asi'){throw 'Exit the launcher first'}
    }
}
Assert-LeonidaStopped
function Get-EnvironmentHashes {
    foreach($name in 'vodka.exe','vodka-launcher.exe','launcher-config.json','bindings.ini','vise.ini'){
        (Get-FileHash -LiteralPath (Join-Path $app $name)).Hash
    }
    # The developer launcher works independently of both legacy wrapper names.
    foreach($name in '..\启动修复版.cmd','..\启动修复版.cmd.disabled'){
        $path=Join-Path $app $name
        if(Test-Path -LiteralPath $path -PathType Leaf){
            "$name $((Get-FileHash -LiteralPath $path).Hash)"
        }
    }
}
$before=Get-EnvironmentHashes
foreach($dir in 'plugins','scripts'){
    $folder=Get-Item -LiteralPath "$app\$dir"
    if($folder.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected link'}
}
foreach($old in 'plugins\fishsub-audio.asi','scripts\fishsub_audio.luau'){
    if(Test-Path -LiteralPath "$app\$old"){throw "Another subtitle module is active: $old"}
}
$files=[ordered]@{'build\catalog.bin'='plugins\LeonidaCue\catalog.bin';'third_party\minhook\LICENSE.txt'='plugins\LeonidaCue\MinHook-LICENSE.txt';'diagnostic.luau'='scripts\diagnostic.luau';'build\LeonidaAudioBridge.asi'='plugins\LeonidaAudioBridge.asi'}
foreach($src in $files.Keys){
    $null=Get-FileHash -LiteralPath "$PSScriptRoot\$src"
}
$folder=New-Item -ItemType Directory -Path "$app\plugins\LeonidaCue" -Force
if($folder.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected link'}
foreach($src in $files.Keys){
    $target=Join-Path $app $files[$src]
    if((Test-Path -LiteralPath $target) -and ((Get-Item -LiteralPath $target).Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Unexpected linked file'}
    if((Test-Path -LiteralPath $target -PathType Leaf) -and
       (Get-FileHash -LiteralPath $target).Hash -eq (Get-FileHash -LiteralPath "$PSScriptRoot\$src").Hash){continue}
    $stage=$target+'.lc080-tmp'
    if(Test-Path -LiteralPath $stage){throw "Already staged: $stage"}
    Copy-Item -LiteralPath "$PSScriptRoot\$src" -Destination $stage
    $hash=(Get-FileHash -LiteralPath "$PSScriptRoot\$src").Hash
    if((Get-FileHash -LiteralPath $stage).Hash -ne $hash){throw 'Staging failed'}
    Assert-LeonidaStopped
    Move-Item -LiteralPath $stage -Destination $target -Force
    if((Get-FileHash -LiteralPath $target).Hash -ne $hash){throw 'Hash mismatch'}
    Write-Output "$hash $target"
}
if(Compare-Object $before (Get-EnvironmentHashes)){throw 'Launcher or configuration changed during installation'}
Write-Output 'PASS launcher, core, startup script and settings hashes unchanged'
