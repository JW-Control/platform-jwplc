@echo off
setlocal EnableExtensions
title Cargar red de 10 JWPLC Basic v3
cd /d "%~dp0"
set "ESP=%~dp0archivos\esptool.exe"
if not exist "%ESP%" goto sinextraer
if not exist "%~dp0respaldos" mkdir "%~dp0respaldos"

:otra
echo.
echo ============================================================
echo   Carga de la red de 10 JWPLC Basic v3
echo   Primero los esclavos y al final el maestro (0001).
echo ============================================================
echo Puertos conectados:
powershell -NoProfile -Command "[System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object -Unique | ForEach-Object { '   ' + $_ }"
echo.
set "NUM="
set /p "NUM=Numero de la placa (1 2 3 4 6 7 8 9 10 11): "
if not defined NUM goto otra
set "N4="
for %%A in (1 01 001 0001) do if "%NUM%"=="%%A" set "N4=0001"
for %%A in (2 02 002 0002) do if "%NUM%"=="%%A" set "N4=0002"
for %%A in (3 03 003 0003) do if "%NUM%"=="%%A" set "N4=0003"
for %%A in (4 04 004 0004) do if "%NUM%"=="%%A" set "N4=0004"
for %%A in (6 06 006 0006) do if "%NUM%"=="%%A" set "N4=0006"
for %%A in (7 07 007 0007) do if "%NUM%"=="%%A" set "N4=0007"
for %%A in (8 08 008 0008) do if "%NUM%"=="%%A" set "N4=0008"
for %%A in (9 09 009 0009) do if "%NUM%"=="%%A" set "N4=0009"
for %%A in (10 010 0010) do if "%NUM%"=="%%A" set "N4=0010"
for %%A in (11 011 0011) do if "%NUM%"=="%%A" set "N4=0011"
if not defined N4 echo Ese numero no esta en la red.
if not defined N4 goto otra

set "COM="
set /p "COM=Puerto COM (solo el numero, por ejemplo 5): "
if not defined COM goto otra
set "COM=%COM:COM=%"
set "COM=COM%COM%"

set "APP=esclavo.bin"
if "%N4%"=="0001" set "APP=maestro.bin"

for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd_HHmmss"') do set "FECHA=%%T"
set "RES=%~dp0respaldos\nvs_%N4%_%FECHA%.bin"

echo.
echo [1 de 2] Copiando la configuracion de la placa %N4% en %COM%...
"%ESP%" --chip esp32s3 --port %COM% --baud 921600 read-flash 0x9000 0x5000 "%RES%"
if errorlevel 1 goto fallocopia
if not exist "%RES%" goto fallocopia
for %%F in ("%RES%") do if not "%%~zF"=="20480" goto fallocopia

echo.
echo [2 de 2] Grabando %APP% en la placa %N4%...
"%ESP%" --chip esp32s3 --port %COM% --baud 921600 --after watchdog-reset write-flash -z 0x0 "%~dp0archivos\bootloader.bin" 0x8000 "%~dp0archivos\partitions.bin" 0xe000 "%~dp0archivos\boot_app0.bin" 0x10000 "%~dp0archivos\%APP%" 0xEF0000 "%~dp0archivos\numero_%N4%.bin" 0xF00000 "%~dp0archivos\recuperacion.bin"
if errorlevel 1 goto fallograbar
echo.
echo *** PLACA %N4% LISTA. Ya se puede desconectar el USB. ***
goto otra

:fallocopia
echo.
echo *** NO SE GRABO NADA: no se pudo copiar la configuracion. ***
echo Revisar el puerto COM y que no este abierto en otro programa, y repetir.
goto otra

:fallograbar
echo.
echo *** LA GRABACION NO TERMINO. Repetir la carga de la placa %N4%. ***
goto otra

:sinextraer
echo Primero extrae todo el .zip en una carpeta y abre CARGAR.bat desde ahi.
pause
