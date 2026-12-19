# Developer build step. Players receive just the resulting executable.
param([Parameter(Mandatory)][string]$Output,[string]$App)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$catalog=if($App){"$App/plugins/LeonidaCue/LeonidaCatalog.exe"}else{"$Output/LeonidaCatalog.exe"}
$bridge=if($App){"$App/plugins/LeonidaAudioBridge.asi"}else{"$Output/LeonidaAudioBridge.asi"}
$files=@($catalog,"$root/third_party/minhook/LICENSE.txt","$root/runtime/diagnostic.luau",$bridge,"$root/runtime/LeonidaCue.ini", "$root/LICENSE", "$root/THIRD_PARTY_NOTICES.md")
$resources=for($i=0;$i -lt $files.Count;$i++){
    $path=(Resolve-Path -LiteralPath $files[$i]).Path
    if($path.Contains(',')){throw "csc resource paths cannot contain commas: $path"}
    "/resource:$path,file$i"
}
$compiler="$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
$source=(Get-ChildItem -LiteralPath "$root/installer" -Filter '*.cs' -File).FullName
& $compiler /nologo /platform:x64 /optimize+ /codepage:65001 /target:exe /r:System.Web.Extensions.dll /r:System.Windows.Forms.dll /r:System.Drawing.dll "/out:$Output\LeonidaInstaller.exe" @resources "$root\src\catalog\GamePath.cs" @source
if($LASTEXITCODE){throw 'Installer build failed'}
