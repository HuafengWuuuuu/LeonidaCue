# Build a source-only tree with no dependency on the private development checkout.
param([string]$Version='0.8.30', [switch]$Staging)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/paths.ps1"
if($Version -notmatch '^\d+\.\d+\.\d+$'){throw 'Invalid version'}
$out=if($Staging){
    Join-Path $BuildDir ("source-"+[guid]::NewGuid().ToString('N'))
}else{
    Join-Path $LocalRoot "release/LeonidaCue-$Version"
}
if(Test-Path -LiteralPath $out){throw "Already exists: $out"}
New-Item -ItemType Directory -Path "$out/src/catalog","$out/runtime","$out/third_party","$out/scripts" | Out-Null
Copy-Item -LiteralPath "$ProjectRoot/README.md" -Destination $out
Copy-Item -LiteralPath "$PSScriptRoot/release-build.ps1" -Destination "$out/build.ps1"
Copy-Item -LiteralPath "$PSScriptRoot/installer.ps1" -Destination "$out/scripts"
New-Item -ItemType Directory -Path "$out/installer" | Out-Null
Get-ChildItem -LiteralPath "$ProjectRoot/installer" -File -Filter '*.cs' | Copy-Item -Destination "$out/installer"
Copy-Item -LiteralPath "$ProjectRoot/runtime/LeonidaCue.ini","$ProjectRoot/runtime/diagnostic.luau" -Destination "$out/runtime"
Copy-Item -LiteralPath "$ProjectRoot/third_party/minhook" -Destination "$out/third_party" -Recurse
foreach($name in 'Program.cs','Audio.cs','Broadcast.cs','GamePath.cs'){
    Copy-Item -LiteralPath "$ProjectRoot/src/catalog/$name" -Destination "$out/src/catalog"
}
# Keep only files reachable from the plugin.
$queue=[Collections.Generic.Queue[string]]::new()
$queue.Enqueue('bridge.cpp')
while($queue.Count){
    $file=$queue.Dequeue()
    if($file -notmatch '^[a-z0-9_]+\.(hpp|cpp)$'){throw "Unexpected file $file"}
    if(Test-Path -LiteralPath "$out/src/$file"){continue}
    Copy-Item -LiteralPath "$ProjectRoot/src/$file" -Destination "$out/src"
    foreach($line in Get-Content -LiteralPath "$out/src/$file"){
        if($line -match '^\s*#include\s+"([^"]+\.hpp)"'){$queue.Enqueue($Matches[1])}
    }
}
@"
/build/
/.vs/
*.user
*.zip
*.sqlite*
*.bin
*.wav
*.lcad
*.tsv
*.log
*.asi
*.exe
*.pdb
*.obj
*.lib
*.exp
leonida-diagnostics/
leonida-recordings/
"@ |Set-Content "$out/.gitignore" -Encoding ascii
Write-Output $out
