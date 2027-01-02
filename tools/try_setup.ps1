# Installs Backdrop, starts it, asks it something, updates over it while it runs, and uninstalls it. Only for a machine nobody uses: it refuses to run where Backdrop is already installed.
param([Parameter(Mandatory)][string]$Setup, [string]$Pictures)
$ErrorActionPreference = 'Stop'; $to = "$env:LOCALAPPDATA\Programs\Backdrop"; $data = "$env:LOCALAPPDATA\Backdrop"; $wrong = 0
if (-not $env:CI -or (Test-Path $to) -or (Test-Path $data)) { throw 'This is only for an empty test machine.' }
function Check([string]$Name, [bool]$Ok, $More) { if ($Ok) { "right  $Name" } else { $script:wrong++; "WRONG  $Name   [$More]" } }
function Until([scriptblock]$F, [int]$Seconds = 15) { $t = [Diagnostics.Stopwatch]::StartNew(); while ($t.Elapsed.TotalSeconds -lt $Seconds) { if (& $F) { return $true }; Start-Sleep -Milliseconds 150 }; $false }
function Names { @(Get-Process 'Backdrop*' -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$to\*" } | ForEach-Object ProcessName | Sort-Object -Unique) }
function Install { $p = Start-Process $Setup '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/LOG=$env:TEMP\setup.log" -PassThru -Wait; $p.ExitCode }

function Shot([string]$Name) { if (-not $Pictures) { return }; New-Item -ItemType Directory -Force $Pictures | Out-Null; Add-Type -AssemblyName System.Drawing, System.Windows.Forms; $r = [Windows.Forms.SystemInformation]::VirtualScreen; $b = [Drawing.Bitmap]::new($r.Width, $r.Height); [Drawing.Graphics]::FromImage($b).CopyFromScreen($r.Location, [Drawing.Point]::Empty, $r.Size); $b.Save("$Pictures\$Name.png") }

"$((Get-CimInstance Win32_OperatingSystem).Caption) $env:PROCESSOR_ARCHITECTURE"
$code = Install; Check 'it installs without an administrator' ($code -eq 0 -and (Test-Path "$to\Backdrop.exe")) $code
Check 'the test program is not in it' (-not (Test-Path "$to\enginetest.exe"))
Check 'it is in the Start menu' (Test-Path "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\Backdrop.lnk")
Start-Process "$to\Backdrop.exe" start; Check 'it starts' (Until { (Names) -contains 'Backdrop' }) (Names); Start-Sleep 2
& "$to\Backdrop.exe" open; Check 'its window opens' (Until { Get-Process 'Backdrop Window' -ErrorAction SilentlyContinue | Where-Object MainWindowHandle -ne 0 } 30) (Names); Start-Sleep 3
Start-Sleep 5; Shot 'window'; Check 'and stays open' ((Names) -contains 'Backdrop Window') (Names)
$code = Install; Check 'an update ends it, and succeeds' ($code -eq 0 -and -not (Names)) "$code $(Names)"
Start-Process "$to\Backdrop.exe" start; [void](Until { (Names) -contains 'Backdrop' }); Start-Sleep 1; & "$to\Backdrop.exe" set start 1; Start-Sleep 1
$run = { (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -ErrorAction SilentlyContinue).Backdrop }; Check 'it can start with Windows' ("$(& $run)" -like "*$to\Backdrop.exe*") (& $run)
Start-Process "$to\unins000.exe" '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait; $gone = Until { -not (Names) -and -not (Test-Path "$to\Backdrop.exe") }
Check 'uninstalled, nothing of it runs or stays' ($gone -and -not (Test-Path $to) -and -not (& $run)) "$(Names) | $(Get-ChildItem $to -Recurse -ErrorAction SilentlyContinue | ForEach-Object Name) | $(& $run)"
Check 'but the settings do' (Test-Path "$data\state.txt")
Get-Content "$data\log.txt" -ErrorAction SilentlyContinue | Select-Object -Last 12; if ($wrong) { Get-Content "$env:TEMP\setup.log" -Tail 30; exit 1 }
