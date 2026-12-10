@echo off
rem Duplo clique (ou arraste o .ipa / a parte .001 para cima deste arquivo).
rem Instala o que faltar (Python, LLVM, compilador C) e roda a fase 1.
chcp 65001 >nul
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup_windows.ps1" %*
echo.
pause
