param([switch]$TestOnly,[string]$Tools="$HOME\Documents\Codex\2026-12-12\gta-vodka-xbox\work\water1816",
      [string]$Vise="$HOME\Documents\Codex\2026-12-12\gta-vodka-xbox\work\fishsub-direct-prototype\sdk\VISE-Offline-Luau-0.1.0-windows-x64\include")
$ErrorActionPreference="Stop"
$vc="$Tools\msvc\VC\Tools\MSVC\14.44.35207"
$kit="$Tools\sdk\c"
$inc="$kit\Include\10.0.26100.0"
$env:PATH="$vc\bin\Hostx64\x64;$env:PATH"
$env:INCLUDE="$vc\include;$inc\ucrt;$inc\shared;$inc\um;$inc\winrt;$Vise"
$env:LIB="$vc\lib\x64;$vc\lib\onecore\x64;$kit\ucrt\x64;$kit\um\x64"
Push-Location $PSScriptRoot
try {
    $opts=@('/nologo','/EHsc','/std:c++20','/utf-8','/O2','/MT','/W3')
    New-Item -ItemType Directory -Force build | Out-Null
    foreach($unit in 'bridge','test_capture','test080','test_voice','test_priority','test_mix'){
        if($TestOnly -and $unit -ne 'test080'){continue}
        [string[]]$flags=if($unit -eq 'bridge'){@('/LD','/link','/OUT:build\LeonidaAudioBridge.asi','/IMPLIB:build\bridge.lib')}else{@("/Febuild\$unit.exe")}
        & cl.exe @opts "$unit.cpp" "/Fobuild\$unit.obj" @flags
        if($LASTEXITCODE){throw "build failed: $unit"}
    }
}finally{Pop-Location}
