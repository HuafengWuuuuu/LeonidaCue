# Legacy developer entry point. The executable owns all discovery and file changes.
param([Alias('Target')][string]$app,[switch]$VerifyOnly,[switch]$List,[switch]$Rollback,[string]$Pack)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/paths.ps1"
if(!$app -and !$List){$app=$Paths.app}
$action=if($List){'--list'}elseif($VerifyOnly){'--verify'}elseif($Rollback){'--rollback'}else{'--install'}
$options=@($action)
if($app){$options+='--target',$app}
if($Pack){$options+='--pack',$Pack}
& "$BuildDir/LeonidaInstaller.exe" @options
if($LASTEXITCODE){throw 'Installer operation failed'}
