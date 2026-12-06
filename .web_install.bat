@echo off
cd /d "C:\Users\IGISCO\Documents\GitHub\F2S-studio\web"
if exist node_modules rmdir /s /q node_modules
if exist pnpm-lock.yaml del pnpm-lock.yaml
set "STORE=C:\Users\IGISCO\Documents\GitHub\F2S-studio\web\.pnpm-store"
"C:\Users\IGISCO\.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\node\bin\node.exe" "C:\Users\IGISCO\.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\pnpm\bin\pnpm.mjs" install --config.store-dir="%STORE%" --reporter=append-only > install.log 2>&1
echo INSTALL_EXIT=%errorlevel% >> install.log
echo FINISHED >> install.log
