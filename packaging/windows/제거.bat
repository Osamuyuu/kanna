@echo off
setlocal
rem Kanna VST3 uninstaller
set "DST=%CommonProgramW6432%\VST3\Kanna.vst3"
rem (see the installer: the path reaches PowerShell through the environment)
set "KANNA_SELF=%~f0"
rem set while the outcome depends on a copy that was started with administrator rights
set "ASKED="
if not exist "%DST%" (
    echo Not installed: %DST%
    goto :end
)

rem "/elevated" marks the copy of this script that was started with administrator rights below (it never asks again)
if /i "%~1"=="/elevated" goto :remove

rem Administrator already? fltmc only runs with administrator rights.
fltmc >nul 2>&1
if not errorlevel 1 goto :remove

rem (see the installer: from a path with these characters Windows never starts the copy with administrator rights)
for /f "tokens=1* delims=&^" %%a in ("%KANNA_SELF%") do if not "%%b"=="" goto :badpath
for /f "tokens=1* delims= " %%a in ("%KANNA_SELF%") do if "%%b"=="" (set "BAD=(,;=") else (set "BAD=@")
for /f "tokens=1* delims=%BAD%" %%a in ("%KANNA_SELF%") do if not "%%b"=="" goto :badpath

echo Asking for administrator permission - click "Yes" in the Windows prompt...
set "ASKED=1"
powershell -NoProfile -Command "try { Start-Process -FilePath $env:KANNA_SELF -ArgumentList '/elevated' -Verb RunAs -Wait -ErrorAction Stop } catch { Write-Host ('  reason: ' + $_.Exception.Message); exit 1 }"
if errorlevel 1 (
    echo [FAIL] Administrator permission was not granted. Nothing was removed.
    goto :end
)
goto :verify

:badpath
echo [FAIL] Windows cannot start this file as administrator from this folder. Nothing was removed.
echo        One of these characters in the path is in the way: ^& ^^ ^( , ; = @
echo        "%KANNA_SELF%"
echo        Move this folder to a simple place such as C:\Kanna and run it again.
goto :end

:remove
rem The Kanna.vst3 folder or, from another way of installing, one file of that name. A program that has Kanna
rem loaded keeps the plug-in file locked: then nothing is removed (not the rest of the folder around it either).
set "OLD=%DST%\Contents\x86_64-win\Kanna.vst3"
if not exist "%DST%\" set "OLD=%DST%"
if exist "%OLD%" (
    rem a file copied by hand can be read-only: it could not be opened below either, and is not in use
    attrib -r "%OLD%" >nul 2>&1
    2>nul ( >>"%OLD%" (call ) ) || goto :removed
)
if exist "%DST%\" (rmdir /s /q "%DST%" >nul 2>&1) else (del /f /q "%DST%" >nul 2>&1)
:removed
if /i "%~1"=="/elevated" exit /b

:verify
if not exist "%DST%" goto :ok
echo [FAIL] Could not remove %DST%
echo        Close Studio One and any other program that has Kanna loaded, then run this again.
if defined ASKED echo        If no program has Kanna open: Windows may not have started the administrator step from this folder.
if defined ASKED echo        Move this folder to a simple place such as C:\Kanna and run it again.
goto :end
:ok
echo [OK] Removed %DST%
:end
if /i not "%~1"=="/nopause" pause
