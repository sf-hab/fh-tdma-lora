# Build the firmware and flash it to every connected board, mixed board types
# included, all boards at once.
#
#   .\upload_all.ps1                      # every board found, each with its build
#   .\upload_all.ps1 -Ports COM3,COM5     # only these ports
#   .\upload_all.ps1 -Env lora32_v21      # build for USB-serial boards (default heltec_v3)
#   .\upload_all.ps1 -XiaoEnv xiao_s3_wio # build for native-USB XIAO boards (default xiao_s3_wio_voice)
#   .\upload_all.ps1 -RakEnv rak3401_1w   # build for RAK WisBlock boards (default rak4631)
#   .\upload_all.ps1 -OneAtATime          # flash in turn instead of all at once
#
# Which build goes to which port:
#   1. boards.txt next to this script, if it lists the port: one "COMx env" per line,
#      e.g.  COM9 xiao_s3_wio_voice    (# starts a comment)
#   2. otherwise the USB chip: CP210x / CH9102 / CH340 (Heltec, LilyGO, T-Beam) get -Env,
#      the ESP32-S3's own USB (XIAO) gets -XiaoEnv, a RAK WisBlock (nRF52840) gets -RakEnv.
#      A RAK 1 W kit looks the same as a RAK4631 on USB: list it in boards.txt (COMx rak3401_1w).
# Each build is compiled once, then every port is flashed in parallel.
#
# If Windows blocks the script, run it as:
#   powershell -ExecutionPolicy Bypass -File .\upload_all.ps1
# or double-click upload_all.bat. Close every serial monitor (PuTTY, log_all) first.

param(
    [string[]]$Ports = @(),
    [string]$Env = "heltec_v3",
    [string]$XiaoEnv = "xiao_s3_wio_voice",
    [string]$RakEnv = "rak4631",
    [switch]$OneAtATime
)

$ErrorActionPreference = "Stop"
# Via upload_all.bat (powershell -File) "-Ports COM3,COM5" arrives as one string: split it.
$Ports = @($Ports | ForEach-Object { $_ -split "," } | Where-Object { $_ })
Set-Location -Path $PSScriptRoot

# Find PlatformIO: on PATH, or where the VS Code extension installs it.
$pio = (Get-Command pio -ErrorAction SilentlyContinue).Source
if (-not $pio) {
    $pio = Join-Path $env:USERPROFILE ".platformio\penv\Scripts\pio.exe"
    if (-not (Test-Path $pio)) {
        Write-Host "PlatformIO not found. Install the PlatformIO extension in VS Code first." -ForegroundColor Red
        exit 1
    }
}

# boards.txt: port -> env overrides.
$map = @{}
$mapFile = Join-Path $PSScriptRoot "boards.txt"
if (Test-Path $mapFile) {
    foreach ($l in Get-Content $mapFile) {
        $t = ($l -replace "#.*$", "").Trim()
        if ($t -match "^(COM\d+)\s+(\S+)$") { $map[$Matches[1].ToUpper()] = $Matches[2] }
    }
}

# Find the boards and pick each one's build.
$devices = & $pio device list --json-output | ConvertFrom-Json
$serialChip = "10C4:EA60|1A86:55D4|1A86:7523"   # CP210x, CH9102, CH340
$nativeUsb = "303A:"                             # Espressif native USB (XIAO ESP32-S3)
$rakUsb = "239A:"                                # Adafruit nRF52 bootloader / core (RAK WisBlock)
if ($Ports.Count -eq 0) {
    $Ports = @($devices | Where-Object { $_.hwid -match "$serialChip|$nativeUsb|$rakUsb" -or $map.ContainsKey($_.port.ToUpper()) } |
        ForEach-Object { $_.port })
    if ($Ports.Count -eq 0) {
        Write-Host "No boards found. Connected serial ports:" -ForegroundColor Yellow
        $devices | ForEach-Object { Write-Host ("  {0}  {1}" -f $_.port, $_.description) }
        Write-Host "Run again with -Ports COMx,COMy, or list them in boards.txt."
        exit 1
    }
}
$plan = @()
foreach ($p in $Ports) {
    $d = $devices | Where-Object { $_.port -eq $p } | Select-Object -First 1
    $e = if ($map.ContainsKey($p.ToUpper())) { $map[$p.ToUpper()] }
         elseif ($d -and $d.hwid -match $nativeUsb) { $XiaoEnv }
         elseif ($d -and $d.hwid -match $rakUsb) { $RakEnv }
         else { $Env }
    $plan += [pscustomobject]@{ Port = $p; Env = $e }
}
Write-Host "Boards:" -ForegroundColor Cyan
$plan | ForEach-Object { Write-Host ("  {0,-6} {1}" -f $_.Port, $_.Env) }

# Build each env once.
# A build that fails leaves out only the boards that need it; the rest are still flashed.
$envs = @($plan.Env | Sort-Object -Unique)
$badEnvs = @()
foreach ($e in $envs) {
    Write-Host "`nBuilding $e ..." -ForegroundColor Cyan
    & $pio run -e $e
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Build $e failed: its boards are left out, the rest are flashed." -ForegroundColor Red
        $badEnvs += $e
    }
}
$skipped = @($plan | Where-Object { $badEnvs -contains $_.Env })
$plan = @($plan | Where-Object { $badEnvs -notcontains $_.Env })

# Flash: nobuild, so parallel uploads don't race on the build folder.
$logDir = Join-Path $PSScriptRoot ".pio\upload_logs"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$ok = @(); $failed = @()
if ($OneAtATime) {
    foreach ($b in $plan) {
        Write-Host "`n=== Uploading $($b.Env) to $($b.Port) ===" -ForegroundColor Cyan
        & $pio run -e $b.Env -t nobuild -t upload --upload-port $b.Port
        if ($LASTEXITCODE -eq 0) { $ok += $b.Port } else { $failed += $b.Port }
    }
} else {
    Write-Host "`nFlashing $($plan.Count) boards at once (logs in $logDir) ..." -ForegroundColor Cyan
    $procs = @()
    foreach ($b in $plan) {
        $log = Join-Path $logDir "$($b.Port).log"
        $pargs = "run -e $($b.Env) -t nobuild -t upload --upload-port $($b.Port)"
        $pr = Start-Process -FilePath $pio -ArgumentList $pargs -NoNewWindow -PassThru `
              -RedirectStandardOutput $log -RedirectStandardError "$log.err"
        $procs += [pscustomobject]@{ Board = $b; Proc = $pr; Log = $log }
    }
    foreach ($x in $procs) {
        $x.Proc.WaitForExit()
        if ($x.Proc.ExitCode -eq 0) {
            $ok += $x.Board.Port
            Write-Host ("  {0,-6} done" -f $x.Board.Port) -ForegroundColor Green
        } else {
            $failed += $x.Board.Port
            Write-Host ("  {0,-6} FAILED, last lines of its log:" -f $x.Board.Port) -ForegroundColor Red
            Get-Content $x.Log, "$($x.Log).err" -ErrorAction SilentlyContinue | Select-Object -Last 8 |
                ForEach-Object { Write-Host "         $_" }
        }
    }
}

Write-Host ""
if ($ok.Count)     { Write-Host ("Uploaded:  " + ($ok -join ", ")) -ForegroundColor Green }
$rc = 0
if ($failed.Count) {
    Write-Host ("Failed:    " + ($failed -join ", ")) -ForegroundColor Red
    Write-Host "For a failed port: close its serial monitor, run again with -Ports COMx -OneAtATime,"
    Write-Host "or hold BOOT/PRG while the upload starts (a XIAO may need BOOT held while plugging in)."
    $rc = 1
}
if ($skipped.Count) {
    Write-Host ("NOT FLASHED, their build failed (" + ($badEnvs -join ", ") + "); they still run their old firmware:") -ForegroundColor Red
    $skipped | ForEach-Object { Write-Host ("  {0,-6} {1}" -f $_.Port, $_.Env) }
    Write-Host "The build's errors are above."
    $rc = 1
}
if ($rc) { exit $rc }
Write-Host "Open a monitor with:  & `"$pio`" device monitor -p COMx -b 115200"
