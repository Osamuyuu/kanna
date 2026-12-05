@echo off
setlocal
rem Kanna VST3 uninstaller
set "DST=%CommonProgramW6432%\VST3\Kanna.vst3"
if not exist "%DST%" (
    echo Not installed: %DST%
    goto :end
)

net session >nul 2>&1
if %errorlevel% neq 0 (
    echo Asking for administrator permission - click "Yes" in the Windows prompt...
    powershell -NoProfile -Command "try { Start-Process -FilePath '%~f0' -ArgumentList '/elevated' -Verb RunAs -Wait -ErrorAction Stop } catch { Write-Host ('  reason: ' + $_.Exception.Message); exit 1 }"
    if errorlevel 1 (
        echo [FAIL] Administrator permission was not granted. Nothing was removed.
        goto :end
    )
    goto :verify
)

rmdir /s /q "%DST%"
if /i "%~1"=="/elevated" exit /b

:verify
if exist "%DST%" (echo [FAIL] Could not remove %DST%) else (echo [OK] Removed %DST%)
:end
if /i not "%~1"=="/nopause" pause
