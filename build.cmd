@echo off
setlocal
cd /d "%~dp0"
set "findVS=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%findVS%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo Microsoft C++ x64 build tools are required. & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
if not exist build mkdir build
if not exist dist mkdir dist
set "OPT=/nologo /std:c++20 /utf-8 /W4 /EHsc /permissive- /O2 /MT /Gy /Zc:__cplusplus /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_WIN32_WINNT=0x0A00 /Isrc /Fo:build\ /Fd:build\rt.pdb"
set "LIBS=windowsapp.lib ole32.lib oleaut32.lib uuid.lib user32.lib gdi32.lib advapi32.lib comctl32.lib shell32.lib setupapi.lib hid.lib gdiplus.lib dwmapi.lib sapi.lib oleacc.lib uiautomationcore.lib crypt32.lib winhttp.lib"
if "%1"=="check" (
 cl %OPT% /MP tests\check.cpp src\link.cpp /Fe:build\check.exe /link /opt:ref /opt:icf %LIBS%
 if errorlevel 1 exit /b 1
 exit /b 0
)
if "%1"=="test" (
 cl %OPT% /DRT_TEST /MP tests\tests.cpp src\speech.cpp src\mic_capture.cpp src\cable.cpp src\controls.cpp src\navigation.cpp src\mimo.cpp src\key_store.cpp /Fe:build\test.exe /link /opt:ref /opt:icf %LIBS%
 if errorlevel 1 exit /b 1
 build\test.exe
 if errorlevel 1 exit /b 1
 exit /b 0
)
set "OUT=dist"
if "%1"=="stage" set "OUT=build\stage"
if not exist "%OUT%" mkdir "%OUT%"
rc /nologo /i src /fo build\app.res src\app.rc
if errorlevel 1 exit /b 1
cl %OPT% /MP src\main.cpp src\engine.cpp src\link.cpp src\speech.cpp src\mic_capture.cpp src\cable.cpp src\controls.cpp src\navigation.cpp src\mimo.cpp src\key_store.cpp build\app.res /Fe:%OUT%\RemoteTalk.exe /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /opt:ref /opt:icf /DYNAMICBASE /NXCOMPAT %LIBS%
if errorlevel 1 exit /b 1
copy /y docs\10RemoteHub-LICENSE.txt %OUT%\NOTICE.txt >nul
if errorlevel 1 exit /b 1
echo %OUT%\RemoteTalk.exe