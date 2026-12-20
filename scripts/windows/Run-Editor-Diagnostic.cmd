@echo off
setlocal
cd /d "%~dp0\..\..\build\presets\windows-msvc-editor-release-legacy"
set "QT_DEBUG_PLUGINS=1"
set "QT_PLUGIN_PATH=%CD%\plugins"
set "QT_QPA_PLATFORM_PLUGIN_PATH=%CD%\plugins\platforms"
echo Running IrrCry Editor with Qt plugin diagnostics enabled...
if not exist "%QT_QPA_PLATFORM_PLUGIN_PATH%\qwindows.dll" (
  echo ERROR: Missing "%QT_QPA_PLATFORM_PLUGIN_PATH%\qwindows.dll"
  pause
  exit /b 2
)
"IrrCry Editor.exe" 2> "%CD%\qt-plugin-debug.log"
echo Qt plugin diagnostic log: "%CD%\qt-plugin-debug.log"
pause
