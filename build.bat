@echo off
rem Build the Marionette x64dbg plugin for both x32dbg (.dp32) and x64dbg (.dp64).
rem Needs Visual Studio with the C++ desktop workload (x86 and x64 tools).
setlocal enableextensions

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo [marionette] vswhere not found; install Visual Studio with C++ tools
  exit /b 1
)
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if "%VSDIR%"=="" (
  echo [marionette] Visual Studio with C++ tools not found
  exit /b 1
)
set "VCVARS=%VSDIR%\VC\Auxiliary\Build\vcvarsall.bat"

set "ROOT=%~dp0"
set "INC=%ROOT%sdk\include"
if not exist "%ROOT%build" mkdir "%ROOT%build"

echo [marionette] building x32 -> build\marionette.dp32
cmd /c ""%VCVARS%" x86 >nul && cl /nologo /LD /EHsc /O2 /MT /DNDEBUG "%ROOT%plugin\plugin.cpp" /I "%INC%" /Fo"%ROOT%build\x32_" /Fe"%ROOT%build\marionette.dp32" /link /DEF:"%ROOT%plugin\plugin.def" "%ROOT%sdk\lib\x32\x32bridge.lib" "%ROOT%sdk\lib\x32\x32dbg.lib""
if errorlevel 1 ( echo [marionette] x32 build FAILED & exit /b 1 )

echo [marionette] building x64 -> build\marionette.dp64
cmd /c ""%VCVARS%" x64 >nul && cl /nologo /LD /EHsc /O2 /MT /DNDEBUG "%ROOT%plugin\plugin.cpp" /I "%INC%" /Fo"%ROOT%build\x64_" /Fe"%ROOT%build\marionette.dp64" /link /DEF:"%ROOT%plugin\plugin.def" "%ROOT%sdk\lib\x64\x64bridge.lib" "%ROOT%sdk\lib\x64\x64dbg.lib""
if errorlevel 1 ( echo [marionette] x64 build FAILED & exit /b 1 )

echo [marionette] done
dir /b "%ROOT%build\*.dp32" "%ROOT%build\*.dp64"
endlocal
