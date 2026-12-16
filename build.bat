@echo off
setlocal
cd /d "%~dp0"
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (
    echo Install Visual Studio with Desktop development with C++.
    exit /b 1
)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist bin mkdir bin
if not exist obj mkdir obj
set "TEMP=%CD%\obj"
set "TMP=%TEMP%"
set "BPTVIEW_VERSION=%~1"
if not defined BPTVIEW_VERSION set "BPTVIEW_VERSION=1.0.0"
rc /nologo /i src /d BPTVIEW_VERSION=%BPTVIEW_VERSION:.=,%,0 /d BPTVIEW_VERSION_TEXT=\"%BPTVIEW_VERSION%\" ^
    /fo obj\BPTView.res src\BPTView.rc || exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /W4 /O2 /MT /GL /MP /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 ^
    /Foobj\ /Febin\BPTView.exe src\*.cpp obj\BPTView.res ^
    /link /SUBSYSTEM:WINDOWS /LTCG /OPT:REF /OPT:ICF /MANIFEST:EMBED /MANIFESTINPUT:src\BPTView.manifest ^
    d2d1.lib dwrite.lib dwmapi.lib windowscodecs.lib ole32.lib oleaut32.lib uuid.lib user32.lib shell32.lib shlwapi.lib comctl32.lib comdlg32.lib
exit /b %errorlevel%
