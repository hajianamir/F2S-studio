@echo off
rem Runs the F2S .NET backend API in its own window.
rem Invoked by start.bat. Uses %~dp0 so it works from any location.
title F2S Backend API
pushd "%~dp0backend\src\Api"
if errorlevel 1 ( echo Cannot enter backend directory & pause & exit /b 1 )
set "ASPNETCORE_ENVIRONMENT=Development"
echo Starting .NET API on http://localhost:5031 ...
dotnet run -c Debug --no-build
echo.
echo The API process has exited.
pause
popd
