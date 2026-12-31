# Runs every engine test, in groups side by side (about 25 seconds). Any short videos will do; Sound is one with a sound track.
# Usage: ./test.ps1 -A one.mp4 -B other.mp4 -Sound third.mp4 [-Out folder]
param([Parameter(Mandatory)][string]$A, [Parameter(Mandatory)][string]$B, [string]$Sound = $B, [string]$Out = "$PSScriptRoot\out", [string[]]$Groups = @('plays,covering,ending,colours', 'parking,switching,failing', 'crashing,explorer,two screens', 'sounding', 'locking,lasting'))
$n = 0
$runs = foreach ($g in $Groups) { $n++; $second = $g -eq 'sounding' ? $Sound : $B; Start-Process "$Out\enginetest.exe" -ArgumentList "`"$A`" `"$second`" `"$g`" $n" -NoNewWindow -PassThru -RedirectStandardOutput "$Out\test$n.txt"; Start-Sleep -Milliseconds 300 }
$runs | ForEach-Object { $null = $_.Handle; $_.WaitForExit() }
1..$n | ForEach-Object { Get-Content "$Out\test$_.txt" }
if ($runs | Where-Object ExitCode) { exit 1 }
