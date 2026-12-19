param([switch]$Replay)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/paths.ps1"
$index=Join-Path $BuildDir 'catalog.bin'
$stamp=Join-Path $BuildDir 'catalog.version'
if (!(Test-Path -LiteralPath $index -PathType Leaf) -or !(Test-Path -LiteralPath $stamp -PathType Leaf) -or
    ((Get-Content -LiteralPath $stamp -Raw).Trim().Split(' '))[-1] -ne (Get-FileHash -LiteralPath $index).Hash) {
    throw 'Missing or invalid test index. Run ./scripts/catalog.ps1 first.'
}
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
    & "$BuildDir/test_runner.exe" "$BuildDir/LeonidaAudioBridge.asi"
    if ($LASTEXITCODE) { throw 'VISE ABI test failed' }
    & "$ProjectRoot/tests/launcher.ps1" -BuildDir $BuildDir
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
