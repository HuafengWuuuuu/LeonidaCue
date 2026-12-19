$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/paths.ps1"
$compiler = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
New-Item -ItemType Directory -Path $BuildDir -Force | Out-Null
$files = (Get-ChildItem -LiteralPath "$ProjectRoot/src/catalog" -Filter '*.cs' -File).FullName
& $compiler /nologo /platform:x64 /optimize+ /codepage:65001 /target:exe /r:System.Web.Extensions.dll /r:System.IO.Compression.dll "/out:$BuildDir\LeonidaCatalog.exe" @files
if ($LASTEXITCODE) { throw 'Catalog helper build failed' }
