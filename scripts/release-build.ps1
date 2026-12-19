param([Parameter(Mandatory)][string]$Vise)
$ErrorActionPreference = 'Stop'
$Vise = (Resolve-Path -LiteralPath $Vise).Path
if (!(Test-Path -LiteralPath "$Vise/vise.h")) { throw 'Expected vise.h in the VISE SDK include directory.' }
$compiler = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
$plugin = 'build/app/plugins/LeonidaCue'
Push-Location -LiteralPath $PSScriptRoot
try {
    New-Item -ItemType Directory -Path $plugin,'build/app/scripts' -Force | Out-Null
    $files = (Get-ChildItem -LiteralPath 'src/catalog' -Filter '*.cs' -File).FullName
    & $compiler /nologo /platform:x64 /optimize+ /codepage:65001 /target:exe /r:System.Web.Extensions.dll /r:System.IO.Compression.dll "/out:$plugin/LeonidaCatalog.exe" @files
    if ($LASTEXITCODE) { throw 'Catalog build failed' }
    $objects = @()
    foreach ($part in 'buffer','hook','trampoline','hde/hde64') {
        $obj="build/mh_$($part.Split('/')[-1]).obj"
        & cl.exe /nologo /c /O2 /MT /W3 "third_party/minhook/src/$part.c" "/Fo$obj"
        if ($LASTEXITCODE) { throw "MinHook build failed for $part" }
        $objects += $obj
    }
    & cl.exe /nologo /EHsc /std:c++20 /utf-8 /O2 /MT /W3 /Isrc /Ithird_party/minhook/include "/I$Vise" src/bridge.cpp @objects /Fobuild/bridge.obj /LD /link /OUT:build/app/plugins/LeonidaAudioBridge.asi /IMPLIB:build/bridge.lib
    if ($LASTEXITCODE) { throw 'Plugin build failed' }
    Copy-Item -LiteralPath 'runtime/LeonidaCue.ini' -Destination $plugin
    Copy-Item -LiteralPath 'runtime/diagnostic.luau' -Destination 'build/app/scripts'
    Copy-Item -LiteralPath 'third_party/minhook/LICENSE.txt' -Destination "$plugin/MinHook-LICENSE.txt"
    Copy-Item -LiteralPath 'LICENSE','THIRD_PARTY_NOTICES.md' -Destination $plugin
    & "$PSScriptRoot/scripts/installer.ps1" -Output "$PSScriptRoot/build" -App "$PSScriptRoot/build/app"
    Write-Output 'Built build/app and build/LeonidaInstaller.exe'
} finally {
    Pop-Location
}
