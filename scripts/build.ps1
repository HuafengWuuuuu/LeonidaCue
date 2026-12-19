param([switch]$TestOnly, [string]$Vise, [switch]$PluginOnly)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/paths.ps1"
if ($PluginOnly -and $TestOnly) { throw 'Choose either PluginOnly or TestOnly' }
if (!$TestOnly) { & "$PSScriptRoot/helper.ps1" }
if (!$Vise) { $Vise = $Paths.vise }
if (!$Vise -or !(Test-Path -LiteralPath "$Vise/vise.h")) { throw 'Specify -Vise <VISE include directory> or set vise in paths.json' }
if (!(Get-Command cl.exe -ErrorAction SilentlyContinue)) { throw 'Run from an x64 Visual Studio Developer PowerShell.' }
Push-Location -LiteralPath $ProjectRoot
try {
    $opts=@('/nologo','/EHsc','/std:c++20','/utf-8','/O2','/MT','/W3','/Isrc','/Ithird_party/minhook/include',"/I$Vise")
    New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
    $mh=@()
    foreach($part in 'buffer','hook','trampoline','hde/hde64'){
        $obj="$BuildDir\mh_$($part.Split('/')[-1]).obj"
        & cl.exe /nologo /c /O2 /MT /W3 "third_party/minhook/src/$part.c" "/Fo$obj"
        if($LASTEXITCODE){throw "MinHook build failed: $part"}
        $mh+=$obj
    }
    $units = if ($PluginOnly) { 'bridge' } elseif ($TestOnly) { 'test_subtitles' } else {
        'bridge','test_spatial','test_level','test_capture','test_subtitles','test_voice','test_priority','test_mix','test_runner','test_layout'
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
    if(!$TestOnly){& "$PSScriptRoot/installer.ps1" -Output $BuildDir}
    Write-Output "Build output: $BuildDir"
} finally {
    Pop-Location
}
