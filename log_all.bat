@echo off
rem Log every connected board's terminal to logs\<date_time>\ (see log_all.ps1).
rem   log_all.bat                  all boards, who/status every 5 min
rem   log_all.bat -EveryMin 2      ask more often
rem   log_all.bat -Ports COM3,COM5 only these ports
rem   log_all.bat -TimingMin 10    also `timing csv` every 10 min (docs\timing.md)
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0log_all.ps1" %*
pause
