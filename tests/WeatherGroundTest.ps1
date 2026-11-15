param([string]$ClientPath=(Join-Path $PSScriptRoot '../../BeiDou-Client'))
$ErrorActionPreference='Stop'
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module (Join-Path $vs 'Common7/Tools/Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x86 -host_arch=x64' | Out-Null
$output=Join-Path $PSScriptRoot '../out/tests/weather-ground'
New-Item -ItemType Directory -Force $output | Out-Null
& cl.exe /nologo /EHsc /std:c++17 /O2 "$PSScriptRoot/WeatherGroundTest.cpp" "/Fo$output/" "/Fe$output/test.exe" oleaut32.lib ole32.lib
if($LASTEXITCODE -ne 0){throw 'Weather ground test build failed'}
& "$output/test.exe" (Resolve-Path $ClientPath).Path
if($LASTEXITCODE -ne 0){throw "Weather ground test failed: $LASTEXITCODE"}
