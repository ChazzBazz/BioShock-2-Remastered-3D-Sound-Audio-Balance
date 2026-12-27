@echo off
rem Double-click to build 3DSoundAndAudioBalance.asi (32-bit). Needs Visual Studio with the C++ tools (the free Community edition is fine).
cd /d "%~dp0"

where cl >nul 2>nul
if %errorlevel%==0 goto build

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto novs
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSROOT=%%i"
if not defined VSROOT goto novs
call "%VSROOT%\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 goto novs

:build
echo Building 32-bit 3DSoundAndAudioBalance.asi ...
rc /nologo 3DSoundAndAudioBalance.rc
if errorlevel 1 goto failed
cl /nologo /O2 /MT /LD /EHsc 3DSoundAndAudioBalance.cpp 3DSoundAndAudioBalance.res /link /OUT:3DSoundAndAudioBalance.asi
if errorlevel 1 goto failed
echo.
echo Build finished: 3DSoundAndAudioBalance.asi is in this folder.
goto done

:failed
echo.
echo BUILD FAILED. Copy the error lines above and send them over.

:done
pause
goto :eof

:novs
echo Could not find Visual Studio. Open the "x86 Native Tools Command Prompt for VS" instead,
echo cd to this folder, and run build_3dsoundandaudiobalance.bat from there.
pause
