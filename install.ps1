param([string]$app='E:\Game\vodka-win64-070-1816\app',[string]$root='E:\Game\vodka-leonida-cue')
$ErrorActionPreference='Stop'
$dst="$root\app"
if(Test-Path $root){throw 'Destination already present'}
New-Item -ItemType Directory -Path "$dst\plugins","$dst\scripts","$dst\cache","$dst\logs","$dst\mods"|Out-Null
Get-ChildItem $app -File | Where-Object {$_.Extension -notin '.log','.previous'} | Copy-Item -Destination $dst
foreach($dir in 'D3D12','dlss','fsr','licenses','mfg','profiles','shader-replace','streamline','webview','xess'){
 Copy-Item "$app\$dir" $dst -Recurse
}
Copy-Item "$app\plugins\vise-luau.asi" "$dst\plugins"
Copy-Item "$PSScriptRoot\LeonidaAudioBridge.asi" "$dst\plugins"
Copy-Item "$PSScriptRoot\diagnostic.luau" "$dst\scripts"
$cfg=Get-Content "$app\launcher-config.json" -Raw|ConvertFrom-Json
foreach($k in 'larpExe','cacheDir','bindings','shaderReplace','modsDir'){$cfg.paths.$k=$cfg.paths.$k.Replace($app,$dst)}
[IO.File]::WriteAllText("$dst\launcher-config.json",($cfg|ConvertTo-Json -Depth 60))
Copy-Item "$app\..\启动修复版.cmd" "$root\Launch.cmd"
& "$root\Launch.cmd" --check
if($LASTEXITCODE){throw 'Launcher failed'}
