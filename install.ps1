param([string]$app='E:\Game\vodka-win64-070-1816\app')
$ErrorActionPreference='Stop'
if(Get-Process vodka,vodka-launcher -ErrorAction SilentlyContinue){throw 'Exit VODKA first'}
foreach($dir in 'plugins','scripts'){
 $folder=Get-Item -LiteralPath "$app\$dir"
 if($folder.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected link'}
}
$files=@{'LeonidaAudioBridge.asi'='plugins';'diagnostic.luau'='scripts'}
foreach($name in $files.Keys){
 $null=Get-FileHash -LiteralPath "$PSScriptRoot\$name"
}
foreach($old in 'plugins\fishsub-audio.asi','scripts\fishsub_audio.luau'){
 if(Test-Path -LiteralPath "$app\$old"){
  if(Test-Path -LiteralPath "$app\$old.disabled"){throw 'Disabled file exists'}
  Rename-Item -LiteralPath "$app\$old" -NewName ([IO.Path]::GetFileName($old)+'.disabled')
 }
}
foreach($name in $files.Keys){
 $target=Join-Path "$app\$($files[$name])" $name
 Copy-Item -LiteralPath "$PSScriptRoot\$name" -Destination $target -Force
 if((Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath "$PSScriptRoot\$name").Hash){throw 'Hash mismatch'}
 Write-Output $target
}
