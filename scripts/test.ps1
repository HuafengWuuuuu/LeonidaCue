param([switch]$Replay)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/paths.ps1"
if (!(Test-Path -LiteralPath "$BuildDir/catalog.bin")) { throw 'Build the local catalogue first.' }
$oldPythonPath, $oldBytecode = $env:PYTHONPATH, $env:PYTHONDONTWRITEBYTECODE
Push-Location -LiteralPath $LocalRoot
try {
    $env:PYTHONPATH = "$ProjectRoot/tools;$ProjectRoot/tests/python;$BuildDir/emulator;$BuildDir/ui-test;$oldPythonPath"
    $env:PYTHONDONTWRITEBYTECODE = '1'
    python -m unittest discover -s "$ProjectRoot/tests/python"
    if ($LASTEXITCODE) { throw 'Python tests failed' }
    foreach ($unit in 'test_level','test_spatial088','test_mix','test_priority','test080','test_voice') {
        & "$BuildDir/$unit.exe"
        if ($LASTEXITCODE) { throw "Test failed: $unit" }
    }
    if ($Replay) {
        if (!(Test-Path -LiteralPath "$BuildDir/replay080.txt")) { throw 'Missing replay080.txt' }
        & "$BuildDir/test080.exe" replay
        if ($LASTEXITCODE) { throw 'Replay failed' }
    }
    python "$ProjectRoot/tools/panel083.py"
    if ($LASTEXITCODE) { throw 'Panel tests failed' }
    python "$ProjectRoot/tests/python/test_capture.py"
    if ($LASTEXITCODE) { throw 'Capture tests failed' }
} finally {
    Pop-Location
    $env:PYTHONPATH, $env:PYTHONDONTWRITEBYTECODE = $oldPythonPath, $oldBytecode
}
