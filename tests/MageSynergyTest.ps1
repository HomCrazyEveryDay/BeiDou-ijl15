param([string]$outputDir = (Join-Path $env:TEMP ('beidou-mage-' + [guid]::NewGuid().ToString('N'))))
$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installationPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $installationPath) { throw 'Visual Studio C++ build tools were not found.' }
Import-Module (Join-Path $installationPath 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $installationPath -SkipAutomaticLocation -DevCmdArguments '-arch=x86 -host_arch=x64' | Out-Null
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
$outputDir = (Resolve-Path $outputDir).Path
$output = Join-Path $outputDir 'MageSynergyTest.exe'
$sourceDir = Join-Path $PSScriptRoot '..\ezorsia'
$visibility = [IO.File]::ReadAllText((Join-Path $sourceDir 'PinkBeanVisibility.h'))
$visibility = $visibility.Replace('0x00416563','&ReadActionStub')
[IO.File]::WriteAllText((Join-Path $outputDir 'PinkBeanVisibility.h'), $visibility.Replace('0x004E8152','0x304E8152'))
$source = [IO.File]::ReadAllText((Join-Path $sourceDir 'MageSynergy.cpp'))
foreach ($address in @('00BEBFA4', '00441AE8', '00403CB7', '00403CDE', '00BEBF6C', '00438A21', '00437D0F', '004E8152', '00664559')) {
    $source = $source.Replace("0x$address", ('0x30' + $address.Substring(2)))
}
[IO.File]::WriteAllText((Join-Path $outputDir 'DamageSyncUnderTest.h'), $source)
$diagnostics = [IO.File]::ReadAllText((Join-Path $sourceDir 'IceFreezeDiagnostics.h'))
$diagnostics = $diagnostics.Replace('0x004E8152','0x304E8152').Replace('0x00539338','0x30539338')
[IO.File]::WriteAllText((Join-Path $outputDir 'IceFreezeDiagnostics.h'), $diagnostics)
$hooks = [IO.File]::ReadAllText((Join-Path $sourceDir 'HpMpAlert.cpp'))
$first = $hooks.IndexOf('static void __fastcall ShowMobDamage_Hook(')
$last = $hooks.IndexOf('using SaveGlobal_t', $first)
if ($first -lt 0 -or $last -le $first) { throw 'Cannot locate production damage receive/display hooks.' }
[IO.File]::WriteAllText((Join-Path $outputDir 'DamageHooksUnderTest.h'), $hooks.Substring($first, $last - $first))
& cl.exe /nologo /std:c++17 /O2 /EHsc "/I$outputDir" "/I$sourceDir" (Join-Path $PSScriptRoot 'MageSynergyTest.cpp') "/Fo:$outputDir\" "/Fe:$output" /link /BASE:0x20000000 /DYNAMICBASE:NO
if ($LASTEXITCODE -ne 0) { throw 'MageSynergyTest compilation failed.' }
$client = (Resolve-Path "$PSScriptRoot/../../BeiDou-Client").Path
$exporter = "$PSScriptRoot/../../tools/BeiDouWzTool/bin/Release/net10.0-windows/BeiDouWzTool.exe"
& $exporter export-canvases --source "$client/Data/Skill/221.img" --path skill/2211002/hit --output "$outputDir/snow" --version GMS
if ($LASTEXITCODE) { throw 'Could not export original snowflake' }
foreach ($id in @(2101005,22161002,2101003,2211004,2201004)) {
    $file = [math]::Floor($id/10000)
    $node = if ($id -eq 22161002) { 'mob/0' } else { 'icon' }
    & $exporter export-canvases --source "$client/Data/Skill/$file.img" --path "skill/$id/$node" --output "$outputDir/$id" --version GMS
    if ($LASTEXITCODE) { throw "Could not export $id" }
}
& $output $client $outputDir "$outputDir/rows.argb"
if ($LASTEXITCODE) { throw 'MageSynergyTest failed' }
Write-Output "Status row samples (BGRA, 83 x 20 per row): $outputDir/rows.argb"
