@echo off
setlocal
chcp 65001 >nul
cd /d "%~dp0"

net session >nul 2>&1
if %errorLevel% neq 0 (
  echo 需要管理员权限，正在请求提升...
  powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
  exit /b
)

echo 开始安全修复接入的移动硬盘（不会格式化）...
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Fix-ExternalDisk.ps1"
echo.
pause
endlocal
