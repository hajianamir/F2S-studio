@echo off
setlocal
set "API_DIR=C:\Users\IGISCO\Documents\GitHub\F2S-studio\backend\src\Api"
echo --- test start /D form (writes marker file) ---
start "TEST WINDOW" /D "%API_DIR%" cmd /k "echo LAUNCHED_OK > "%TEMP%\f2s_launch_test.txt" & exit"
timeout /t 4 /nobreak >nul
if exist "%TEMP%\f2s_launch_test.txt" ( echo MARKER_FOUND & type "%TEMP%\f2s_launch_test.txt" & del "%TEMP%\f2s_launch_test.txt" ) else ( echo NO_MARKER )
exit /b 0
