param(
    [string]$ClientPath=(Join-Path $PSScriptRoot '../../BeiDou-Client'),
    [string]$PacketPath=(Join-Path $PSScriptRoot '../../.tmp/daily-adventure-20261113/server-packet.bin')
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$output=Join-Path $PSScriptRoot '../out/tests/daily-adventure'
New-Item -ItemType Directory -Force $output | Out-Null
$tool=Join-Path $root 'tools/BeiDouWzTool/bin/Release/net10.0-windows/BeiDouWzTool.exe'
foreach($id in @(2430033,5120000,5120001,5120002,5120003,5120004)) {
    $group=if($id -eq 2430033){'Consume/0243'}else{'Cash/0512'}
    & $tool export-canvases --source "$ClientPath/Data/Item/$group.img" --path ($id.ToString('D8')+'/info/icon') --output "$output/$id" --version GMS | Out-Null
    if($LASTEXITCODE -ne 0){throw "Icon export failed: $id"}
}
$py='C:/Users/HomCrazy/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe'
@'
import sys,struct
from pathlib import Path
from PIL import Image
p=Path(sys.argv[1])
for d in p.iterdir():
 if not d.is_dir() or not d.name.isdigit():continue
 files=list(d.glob('*.png'))
 if len(files)!=1:raise ValueError(str(d))
 im=Image.open(files[0]).convert('RGBA')
 (p/('icon'+d.name+'.argb')).write_bytes(struct.pack('<ii',*im.size)+im.tobytes('raw','BGRA'))
'@ | & $py - $output
if($LASTEXITCODE -ne 0){throw 'Icon conversion failed'}
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module (Join-Path $vs 'Common7/Tools/Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x86 -host_arch=x64' | Out-Null
& cl.exe /nologo /utf-8 /EHsc /std:c++14 /O2 "$PSScriptRoot/DailyAdventureTest.cpp" "/Fo$output/" "/Fe$output/test.exe" user32.lib gdi32.lib oleaut32.lib ole32.lib /link /BASE:0x20000000 /DYNAMICBASE:NO
if($LASTEXITCODE -ne 0){throw 'Daily adventure test build failed'}
Push-Location $ClientPath
try { & "$output/test.exe" (Join-Path $ClientPath 'BeiDou.exe') $output $PacketPath; if($LASTEXITCODE -ne 0){throw "Daily adventure test failed: $LASTEXITCODE"} }
finally { Pop-Location }
