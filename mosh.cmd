@echo off
rem mosh.cmd -- launcher for the Windows mosh client.
rem Wraps mosh.ps1 with an execution-policy bypass so it works out of the box.
rem Usage: mosh.cmd [-p Port] [-PredictMode adaptive^|always^|never] user@host [command ...]
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0mosh.ps1" %*
exit /b %ERRORLEVEL%
