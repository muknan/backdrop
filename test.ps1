# Runs every engine test, in groups, four at a time (about 40 seconds): more at once hold each other up at the graphics driver. Any short videos will do; Sound is one with a sound track.
# Usage: ./test.ps1 -A one.mp4 -B other.mp4 -Sound third.mp4 [-Out folder]
param([Parameter(Mandatory)][string]$A, [Parameter(Mandatory)][string]$B, [string]$Sound = $B, [string]$Out = "$PSScriptRoot\out", [string[]]$Groups = @('plays,covering,ending,colours', 'parking,switching,failing,hanging', 'crashing,explorer,two screens', 'sounding,ruling', 'locking,lasting', 'copying', 'choosing,pictures', 'recording', 'listing', 'hours', 'icons', 'pointer,panel', 'painting'), [int]$AtOnce = 4)
$n = 0
$runs = foreach ($g in $Groups) { $n++; while (@(Get-Process enginetest* -ErrorAction SilentlyContinue).Count -ge $AtOnce) { Start-Sleep -Milliseconds 100 }; $second = $g -like 'sounding*' ? $Sound : $B; Copy-Item "$Out\enginetest.exe" "$Out\enginetest$n.exe" -Force; Start-Process "$Out\enginetest$n.exe" -ArgumentList "`"$A`" `"$second`" `"$g`" $n" -NoNewWindow -PassThru -RedirectStandardOutput "$Out\test$n.txt"; Start-Sleep -Milliseconds 300 }
$runs | ForEach-Object { $null = $_.Handle; $_.WaitForExit() }
1..$n | ForEach-Object { Get-Content "$Out\test$_.txt" }
if ($runs | Where-Object ExitCode) { exit 1 }
