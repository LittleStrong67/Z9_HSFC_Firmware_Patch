@echo off
setlocal
set "DIR=%~dp0"
if exist "%DIR%python\pythonw.exe" (
    start "" "%DIR%python\pythonw.exe" "%DIR%build_tool.pyw"
    exit /b 0
)
where pythonw >nul 2>nul
if not errorlevel 1 (
    start "" pythonw "%DIR%build_tool.pyw"
    exit /b 0
)
echo 未找到 pythonw，请使用 Windows Portable 中的启动打包工具.bat。
pause
