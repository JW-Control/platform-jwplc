@echo off
cd /d "%~dp0"
set "COM="
set /p "COM=Puerto COM del maestro 0001 (solo el numero): "
if not defined COM exit /b
set "COM=%COM:COM=%"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0archivos\ver_maestro.ps1" COM%COM%
pause
