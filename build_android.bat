@echo off
rem Fase Android: gera o projeto, compila o APK (Gradle + NDK) e instala no aparelho.
rem uso: build_android.bat [gen | build | install] [--abi arm64-v8a]
chcp 65001 >nul
cd /d "%~dp0"
set CMD=%1
if "%CMD%"=="" set CMD=build
if not "%1"=="" shift
where py >nul 2>nul
if %errorlevel%==0 (py -3 -I tools\android.py %CMD% %1 %2 %3 %4) else (python -I tools\android.py %CMD% %1 %2 %3 %4)
echo.
pause
