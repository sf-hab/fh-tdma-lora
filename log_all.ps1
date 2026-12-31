# Log every connected board's terminal to its own file, with timestamps, and
# ask each board for `who` and `status` every few minutes. Leave it running
# during a bench test; the files in logs\ show what every board did and when.
#
#   .\log_all.ps1                         # all boards found, who/status every 5 min
#   .\log_all.ps1 -EveryMin 2             # ask more often (0 = never ask)
#   .\log_all.ps1 -Ports COM3,COM5        # only these ports
#   .\log_all.ps1 -TimingMin 10           # also `timing csv` every 10 min (24 h / 72 h
#                                         # timing runs: tools\timing_report.py, docs\timing.md)
#   log_all.bat                           # same, from cmd or a shortcut
#
# Files: logs\<date>_<time>\port-COMx.log, one per board (not COMx.log: Windows
# reserves COM1-COM9 as device names, so Copy-Item and Explorer refuse such files), plus all.log with every
# board's lines interleaved in time order (each line tagged with its port and
# call sign). Ctrl+C stops it. Close PuTTY and other serial monitors first:
# a port that is open elsewhere can't be used (it is tried again every few seconds).
# A board whose port goes away (reboot of a native-USB board, power cut, unplugged)
# is opened again when it comes back, logs to the same file, and is asked for
# `status`; boards plugged in later are added too.

[CmdletBinding(PositionalBinding = $false)]
param(
    [Parameter()][string[]]$Ports = @(),
    [Parameter()][double]$EveryMin = 5,
    [Parameter()][string[]]$Ask = @("who", "status"),
    [Parameter()][double]$TimingMin = 0
)

$Given = @($Ports | ForEach-Object { $_ -split "," } | Where-Object { $_ })

# Boards present now: the ports given with -Ports, else every port whose USB id is a
# board's (CP210x, CH9102, CH340, or native USB on the XIAO, T-Beam Supreme and RAK4631).
$VidOf = @{}   # COM port -> USB vendor id, from the last scan
function Find-Ports {
    $found = @(Get-CimInstance Win32_PnPEntity |
        Where-Object { $_.PNPDeviceID -match "VID_10C4&PID_EA60|VID_1A86&PID_55D4|VID_1A86&PID_7523|VID_303A&|VID_2886&|VID_239A&" -and $_.Name -match "\((COM\d+)\)" })
    foreach ($d in $found) {
        if ($d.Name -match "\((COM\d+)\)") { $port = $Matches[1]; if ($d.PNPDeviceID -match "VID_([0-9A-F]{4})") { $script:VidOf[$port] = $Matches[1] } }
    }
    if ($Given.Count -gt 0) { return @($Given) }
    return @($found | ForEach-Object { if ($_.Name -match "\((COM\d+)\)") { $Matches[1] } } | Sort-Object -Unique)
}

if ((Find-Ports).Count -eq 0) {
    Write-Host "No boards found. Serial ports present:" -ForegroundColor Yellow
    [System.IO.Ports.SerialPort]::GetPortNames() | ForEach-Object { Write-Host "  $_" }
    Write-Host "Run again with -Ports COMx,COMy to pick them yourself."
    exit 1
}

$dir = Join-Path $PSScriptRoot ("logs\" + (Get-Date -Format "yyyy-MM-dd_HHmmss"))
New-Item -ItemType Directory -Force -Path $dir | Out-Null
$allLog = Join-Path $dir "all.log"

# One entry per COM port, kept when its board goes away, so a board that comes back
# (reboot, power cut, USB reset) is opened again and goes on logging to the same file.
$boards = [ordered]@{}

function Write-Line($b, [string]$text) {
    $ts = Get-Date -Format "yyyy-MM-dd HH:mm:ss.fff"
    if ($text -match "net \S+, (\S+) \(ID") { $b.Call = $Matches[1] }   # boot banner names the board
    if ($text -match "Back to command mode") {
        $text += "   [was in text mode; log_all left it with Ctrl-C before asking]"
        Write-Host ("{0} {1,-9} {2}" -f $ts.Substring(11), $b.Call, $text) -ForegroundColor Yellow
    }
    Add-Content -Path $b.File -Value "$ts  $text"
    Add-Content -Path $allLog -Value ("$ts  {0,-6} {1,-9} {2}" -f $b.Port, $b.Call, $text)
    if ($text -match "^\s*[*!]") { Write-Host ("{0} {1,-9} {2}" -f $ts.Substring(11), $b.Call, $text) }
}

function Open-Board($b) {
    $sp = New-Object System.IO.Ports.SerialPort $b.Port, 115200, "None", 8, "One"
    $sp.NewLine = "`r`n"
    $sp.ReadTimeout = 50
    # DTR and RTS off: opening the port must not reset an ESP32 board. The RAK4631
    # (nRF52840, USB id 239A) is the exception: it only sends terminal output while
    # DTR is on, and DTR doesn't reset it.
    $sp.DtrEnable = ($VidOf[$b.Port] -eq "239A")
    $sp.RtsEnable = $false
    try { $sp.Open() } catch {
        if ($b.Note -ne "busy") {
            Write-Line $b ("*** can't open {0}: busy (PuTTY, the setup utility or the phone page has it) or not ready; trying again" -f $b.Port)
            $b.Note = "busy"
        }
        return
    }
    $first = -not $b.Seen
    $b.Sp = $sp; $b.Buf = ""; $b.Note = ""; $b.Seen = $true
    Write-Line $b ("*** {0} {1}" -f $(if ($first) { "logging" } else { "port back:" }), $b.Port)
    # Ask for status soon (it names the board); a board that just came back is still booting.
    $b.AskAt = (Get-Date).AddSeconds($(if ($first) { 1 } else { 6 }))
}

function Lost-Board($b, [string]$why) {
    try { $b.Sp.Close() } catch {}
    $b.Sp = $null; $b.Buf = ""
    Write-Line $b "*** port gone ($why): board unplugged, lost power or reset"
}

# Open boards that are new or have come back.
function Scan-Boards {
    $present = Find-Ports
    $names = [System.IO.Ports.SerialPort]::GetPortNames()
    foreach ($p in $present) {
        if (-not $boards.Contains($p)) {
            $boards[$p] = [pscustomobject]@{ Port = $p; Sp = $null; Buf = ""; Call = "?"; File = (Join-Path $dir "port-$p.log");
                                             Seen = $false; Note = ""; AskAt = $null }
        }
    }
    foreach ($b in $boards.Values) {
        if ($b.Sp -and -not $b.Sp.IsOpen) { Lost-Board $b "closed" }
        if ($b.Sp -and ($names -notcontains $b.Port)) { Lost-Board $b "port removed" }
        if (-not $b.Sp -and ($present -contains $b.Port) -and ($names -contains $b.Port)) { Open-Board $b }
    }
}

function Send-Board($b, [string]$cmd) {
    if (-not $b.Sp) { return }
    # Ctrl-C first: it leaves text mode and clears any half-typed line, and never
    # transmits. Without it, a board left in text mode (by the phone page, say)
    # would send the command to the whole net as a text message.
    try { $b.Sp.Write([string][char]3 + "$cmd`r") } catch { Lost-Board $b "write failed"; return }
    Write-Line $b "<<< $cmd"
}

function Send-All([string]$cmd) {
    foreach ($b in $boards.Values) { Send-Board $b $cmd }
}


# Learn each board's call sign from `status` right away, then at the interval.
Scan-Boards
Write-Host ("Logging " + (($boards.Values | Where-Object { $_.Sp }).Port -join ", ") + " to $dir  (Ctrl+C stops; boards that come back or are plugged in later are picked up)") -ForegroundColor Cyan
$nextAsk = (Get-Date).AddSeconds(3)
$nextTiming = (Get-Date).AddSeconds(30)
$nextScan = (Get-Date).AddSeconds(3)
try {
    while ($true) {
        if ((Get-Date) -ge $nextScan) {
            Scan-Boards
            $nextScan = (Get-Date).AddSeconds(3)
        }
        foreach ($b in $boards.Values) {
            if ($b.Sp -and $b.AskAt -and (Get-Date) -ge $b.AskAt) { $b.AskAt = $null; Send-Board $b "status" }
        }
        if ($EveryMin -gt 0 -and (Get-Date) -ge $nextAsk) {
            foreach ($c in $Ask) { Send-All $c; Start-Sleep -Milliseconds 700 }
            $nextAsk = (Get-Date).AddMinutes($EveryMin)
        }
        if ($TimingMin -gt 0 -and (Get-Date) -ge $nextTiming) {
            Send-All "timing csv"
            $nextTiming = (Get-Date).AddMinutes($TimingMin)
        }
        foreach ($b in $boards.Values) {
            if (-not $b.Sp) { continue }
            try { $chunk = $b.Sp.ReadExisting() } catch { Lost-Board $b "read failed"; continue }
            if (-not $chunk) { continue }
            $b.Buf += $chunk
            while (($i = $b.Buf.IndexOf("`n")) -ge 0) {
                # no carriage returns or other control characters: a stray CR hides the
                # timestamp and board name when the log is shown in a terminal
                $line = ($b.Buf.Substring(0, $i) -replace "[\x00-\x08\x0A-\x1F\x7F]", "").TrimEnd()
                $b.Buf = $b.Buf.Substring($i + 1)
                if ($line -match "Net role:.*call (\S+)") { $b.Call = $Matches[1] }
                Write-Line $b $line
            }
        }
        Start-Sleep -Milliseconds 50
    }
} finally {
    foreach ($b in $boards.Values) { if ($b.Sp) { try { $b.Sp.Close() } catch {} } }
    Write-Host "Logs in $dir" -ForegroundColor Cyan
}
