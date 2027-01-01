# Builds everything with the Visual Studio C++ build tools. Usage: ./build.ps1 [-Out folder] [-Only player,copier,backdrop,panel,window,test]
param([string]$Out = "$PSScriptRoot\out", [string[]]$Only = @('player', 'copier', 'backdrop', 'panel', 'window', 'test'))
$ErrorActionPreference = 'Stop'; $Only = $Only | ForEach-Object { $_ -split ',' }
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'The Visual Studio C++ build tools are not installed.' }
if (-not $env:VSCMD_VER) { cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>&1 && set" | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] } } }
$src = "$PSScriptRoot\src"; $obj = "$Out\obj"; New-Item -ItemType Directory -Force $obj | Out-Null
function Run([string]$Exe, [string[]]$With) { $said = & $Exe @With 2>&1; if ($LASTEXITCODE) { $said | Out-Host; throw "$Exe failed ($LASTEXITCODE)" }; $said | Where-Object { "$_" -match 'warning' } | Out-Host }

foreach ($s in 'vs', 'ps') { Run fxc @('/nologo', '/O3', '/T', "${s}_5_0", '/E', $s, '/Vn', "k_$s", '/Fh', "$obj\picture_$s.h", "$src\picture.hlsl") }
foreach ($s in 'vs', 'y', 'uv', 'mixy', 'mixuv', 'small') { Run fxc @('/nologo', '/O3', '/T', $(if ($s -eq 'vs') { 'vs_5_0' } else { 'ps_5_0' }), '/E', $s, '/Vn', "k_record_$s", '/Fh', "$obj\record_$s.h", "$src\record.hlsl") }
$cl = '/nologo', '/std:c++20', '/O2', '/GL', '/MT', '/EHsc', '/W4', '/wd4127', '/wd4324', '/guard:cf', '/utf-8', "/I$obj", "/Fo$obj\"
$link = '/link', '/LTCG', '/MANIFEST:EMBED', "/MANIFESTINPUT:$src\app.manifest", '/OPT:REF', '/OPT:ICF', 'user32.lib', 'gdi32.lib', 'ole32.lib', 'oleaut32.lib', 'uuid.lib'
$parts = @{
  player   = @{ exe = 'Backdrop Player.exe'; libs = 'd3d11.lib', 'dxgi.lib', 'dxguid.lib', 'dcomp.lib', 'mfplat.lib', 'mfreadwrite.lib', 'mfuuid.lib', 'psapi.lib', 'runtimeobject.lib', 'windowscodecs.lib', '/SUBSYSTEM:WINDOWS' }
  copier   = @{ exe = 'Backdrop Copier.exe'; libs = 'd3d11.lib', 'dxgi.lib', 'dxguid.lib', 'mfplat.lib', 'mfreadwrite.lib', 'mfuuid.lib', 'windowscodecs.lib', 'runtimeobject.lib', 'advapi32.lib', 'shell32.lib', 'shcore.lib', 'shlwapi.lib', '/SUBSYSTEM:WINDOWS' }
  backdrop = @{ exe = 'Backdrop.exe'; libs = 'shell32.lib', 'comctl32.lib', 'dwmapi.lib', 'wtsapi32.lib', 'advapi32.lib', 'comdlg32.lib', 'secur32.lib', '/SUBSYSTEM:WINDOWS' }
  panel    = @{ exe = 'Backdrop Panel.exe'; libs = 'd2d1.lib', 'dwrite.lib', 'windowscodecs.lib', 'dwmapi.lib', 'shell32.lib', 'advapi32.lib', '/SUBSYSTEM:WINDOWS' }
  window   = @{ exe = 'Backdrop Window.exe'; libs = 'shell32.lib', 'comctl32.lib', 'dwmapi.lib', 'advapi32.lib', 'dxgi.lib', 'dxguid.lib', 'pdh.lib', 'psapi.lib', 'version.lib', 'runtimeobject.lib', 'winhttp.lib', 'crypt32.lib', '/SUBSYSTEM:WINDOWS' }
  test     = @{ exe = 'enginetest.exe'; libs = 'mfplat.lib', 'mfreadwrite.lib', 'mfuuid.lib', 'psapi.lib', 'shell32.lib', '/SUBSYSTEM:CONSOLE' }
}
if ('window' -in $Only) {                                                          # its pages, and Microsoft's small signed file that finds the Edge component
  Remove-Item "$Out\ui" -Recurse -Force -ErrorAction SilentlyContinue; Copy-Item "$PSScriptRoot\ui" "$Out\ui" -Recurse
  $loader = Get-ChildItem "$vs\Common7\IDE" -Recurse -Filter WebView2Loader.dll -ErrorAction SilentlyContinue | Where-Object { $_.FullName -match '\\win-x64\\' } | Select-Object -First 1
  if (-not $loader -or (Get-AuthenticodeSignature $loader.FullName).Status -ne 'Valid') { throw 'WebView2Loader.dll (win-x64) was not found in Visual Studio. Put the one from the Microsoft.Web.WebView2 package into the output folder.' }
  Copy-Item $loader.FullName $Out
}
$made = foreach ($n in $Only) {                                                    # side by side: each is a program of its own
  $files = @("$src\$n.cpp"); if (-not (Test-Path $files[0])) { continue }
  if (Test-Path "$src\$n.rc") { Run rc @('/nologo', '/fo', "$obj\$n.res", "$src\$n.rc"); $files += "$obj\$n.res" }
  $with = ($cl + $files + "/Fe$Out\$($parts[$n].exe)" + $link + $parts[$n].libs | ForEach-Object { $a = $_ -replace '\\$', '\\'; if ($a -match '\s') { "`"$a`"" } else { $a } }) -join ' '; $said = "$obj\$n.txt"
  $p = Start-Process cl -ArgumentList $with -NoNewWindow -PassThru -RedirectStandardOutput $said -RedirectStandardError "$obj\$n.err.txt"; $null = $p.Handle; @{ name = $n; p = $p; said = $said }
}
foreach ($m in $made) {
  $m.p.WaitForExit(); $t = Get-Content $m.said; if ($m.p.ExitCode) { $t | Out-Host; $bad = $true; continue }; $t | Where-Object { "$_" -match 'warning' } | Out-Host
  "{0,-22} {1,6:N0} KB" -f $parts[$m.name].exe, ((Get-Item "$Out\$($parts[$m.name].exe)").Length / 1KB)
}
if ($bad) { throw 'The build failed.' }
