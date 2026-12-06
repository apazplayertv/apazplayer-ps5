param([ValidateSet('preview', 'test', 'native')][string]$Target = 'preview')
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$linuxRoot = (& wsl -d Ubuntu -- wslpath -a $projectRoot).Trim()
if ($LASTEXITCODE -ne 0) { throw 'Impossible de trouver ce projet dans Ubuntu/WSL.' }
& wsl -d Ubuntu -- bash "$linuxRoot/apaz/build.sh" $Target
exit $LASTEXITCODE
