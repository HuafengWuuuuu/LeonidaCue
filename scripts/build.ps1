param([switch]$TestOnly, [string]$Tools, [string]$Vise, [switch]$PluginOnly)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/paths.ps1"
if ($PluginOnly -and $TestOnly) { throw 'Choose either PluginOnly or TestOnly' }
if (!$TestOnly) { & "$PSScriptRoot/helper.ps1" }
if (!$Tools) { $Tools = $Paths.tools }
if (!$Vise) { $Vise = $Paths.vise }
if (!$Vise -or !(Test-Path -LiteralPath "$Vise/vise.h")) { throw 'Specify -Vise <VISE include directory> or set vise in paths.json' }
$oldPath, $oldInclude, $oldLib = $env:PATH, $env:INCLUDE, $env:LIB
Push-Location -LiteralPath $ProjectRoot
try {
    # Leave tools unset for a standard x64 Visual Studio developer shell.
    if ($Tools) {
        $vc="$Tools\msvc\VC\Tools\MSVC\14.44.35207"
        $kit="$Tools\sdk\c"
        $inc="$kit\Include\10.0.26100.0"
        if (!(Test-Path -LiteralPath "$vc\bin\Hostx64\x64\cl.exe")) { throw 'Invalid portable MSVC path' }
        $env:PATH="$vc\bin\Hostx64\x64;$env:PATH"
        $env:INCLUDE="$vc\include;$inc\ucrt;$inc\shared;$inc\um;$inc\winrt"
        $env:LIB="$vc\lib\x64;$vc\lib\onecore\x64;$kit\ucrt\x64;$kit\um\x64"
    }
    $opts=@('/nologo','/EHsc','/std:c++20','/utf-8','/O2','/MT','/W3','/Isrc','/Ithird_party/minhook/include',"/I$Vise")
    New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
    $mh=@()
    foreach($part in 'buffer','hook','trampoline','hde/hde64'){
        $obj="$BuildDir\mh_$($part.Split('/')[-1]).obj"
        & cl.exe /nologo /c /O2 /MT /W3 "third_party/minhook/src/$part.c" "/Fo$obj"
        if($LASTEXITCODE){throw "MinHook build failed: $part"}
        $mh+=$obj
    }
    $units = if ($PluginOnly) { 'bridge' } elseif ($TestOnly) { 'test080' } else {
        'bridge','test_spatial088','test_level','test_capture','test080','test_voice','test_priority','test_mix'
    }
    foreach ($unit in $units) {
        if ($unit -eq 'bridge') {
            $source = 'src/bridge.cpp'
            $flags = @('/LD','/link',"/OUT:$BuildDir\LeonidaAudioBridge.asi","/IMPLIB:$BuildDir\bridge.lib")
        } else {
            $source = "tests/cpp/$unit.cpp"
            $flags = @("/Fe$BuildDir\$unit.exe")
        }
        & cl.exe @opts $source @mh "/Fo$BuildDir\$unit.obj" @flags
        if($LASTEXITCODE){throw "build failed: $unit"}
    }
    Write-Output "Build output: $BuildDir"
} finally {
    Pop-Location
    $env:PATH, $env:INCLUDE, $env:LIB = $oldPath, $oldInclude, $oldLib
}
