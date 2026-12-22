@echo off
cd /d "%~dp0"
git config core.hooksPath .githooks
if errorlevel 1 (
    echo [ERROR] Failed to enable Git hooks.
    pause
    exit /b 1
)
echo Git hooks are now active.
pause
