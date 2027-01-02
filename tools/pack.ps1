# Packs what build.ps1 made: a zip, and the installer if Inno Setup 6 is there. Usage: tools/pack.ps1 [-From out] [-To packages]
param([string]$From = "$PSScriptRoot\..\out", [string]$To = "$PSScriptRoot\..\packages")
$ErrorActionPreference = 'Stop'; $From = (Resolve-Path $From).Path; New-Item -ItemType Directory -Force $To | Out-Null; $To = (Resolve-Path $To).Path
$version = [regex]::Match((Get-Content "$PSScriptRoot\..\src\version.h" -Raw), '#define VERSION "(.+?)"').Groups[1].Value
$files = 'Backdrop.exe', 'Backdrop Player.exe', 'Backdrop Copier.exe', 'Backdrop Panel.exe', 'Backdrop Window.exe', 'WebView2Loader.dll'
$d = "$From\pack"; if (Test-Path $d) { Remove-Item $d -Recurse -Force }; New-Item -ItemType Directory "$d\Backdrop" | Out-Null          # only what belongs in it, not the test program
foreach ($f in $files) { Copy-Item "$From\$f" "$d\Backdrop\" }; Copy-Item "$From\ui" "$d\Backdrop\ui" -Recurse
$zip = "$To\Backdrop-$version-windows-x64.zip"; if (Test-Path $zip) { Remove-Item $zip }; Compress-Archive "$d\Backdrop" $zip -CompressionLevel Optimal
$iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
if (Test-Path $iscc) { & $iscc /Q "/DVersion=$version" "/DFrom=$d\Backdrop" "/O$To" "$PSScriptRoot\setup.iss"; if ($LASTEXITCODE) { throw "the installer could not be made ($LASTEXITCODE)" } } else { 'Inno Setup 6 is not here: only the zip was made.' }
Get-ChildItem $To | ForEach-Object { '{0,-44} {1,7:N0} KB' -f $_.Name, ($_.Length / 1KB) }
