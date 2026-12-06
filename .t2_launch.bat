@echo off
setlocal
set "API_DIR=C:\Users\IGISCO\Documents\GitHub\F2S-studio\backend\src\Api"
del "%TEMP%\f2s_marker.txt" 2>nul
start "TEST WINDOW" /D "%API_DIR%" cmd /c "cd > "%TEMP%\f2s_marker.txt""
timeout /t 4 /nobreak >nul
if exist "%TEMP%\f2s_marker.txt" (
  echo MARKER_FOUND
  echo Working dir of launched window:
  type "%TEMP%\f2s_marker.txt"
  del "%TEMP%\f2s_marker.txt"
) else (
  echo NO_MARKER
)
exit /b 0
