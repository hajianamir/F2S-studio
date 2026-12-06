@echo off
rem Runs the F2S web UI (Vite dev server) in its own window.
rem Invoked by start.bat. Uses %~dp0 so it works from any location.
title F2S Web UI
pushd "%~dp0web"
if errorlevel 1 ( echo Cannot enter web directory & pause & exit /b 1 )
echo Starting Vite dev server on http://localhost:5173 ...
call npm run dev
echo.
echo The web server has exited.
pause
popd
