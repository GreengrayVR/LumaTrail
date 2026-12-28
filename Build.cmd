@echo off
setlocal
set "LUMATRAIL_SRC=%~dp0src"
set "LUMATRAIL_VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    if defined VSCMD_VER (
        echo Open a regular terminal or an x64 Native Tools Command Prompt and run Build.cmd again.
        exit /b 1
    )
    if exist "%LUMATRAIL_VSWHERE%" (
        for /f "usebackq delims=" %%a in (`"%LUMATRAIL_VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
            call "%%a\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo
            if errorlevel 1 exit /b 1
        )
    )
)
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    echo Install Visual Studio 2022 or Build Tools with Desktop development with C++ and a Windows SDK.
    exit /b 1
)
if not exist "%~dp0build" (
    mkdir "%~dp0build" || exit /b 1
)
pushd "%~dp0build" || exit /b 1
call :build "%~1"
set "LUMATRAIL_BUILD_RESULT=%errorlevel%"
popd
exit /b %LUMATRAIL_BUILD_RESULT%

:build
set "OPTS=/nologo /W4 /std:c++17 /permissive- /utf-8 /O2 /MT /EHsc /fp:fast /guard:cf /D_WIN32_WINNT=0x0A00"
cl %OPTS% "%LUMATRAIL_SRC%\Checks.cpp" /Fe:Checks.exe /link /guard:cf || exit /b 1
Checks.exe || exit /b 1
if /i "%~1"=="checks" exit /b 0
cl %OPTS% "%LUMATRAIL_SRC%\DesktopChecks.cpp" /Fe:DesktopChecks.exe /link /guard:cf || exit /b 1
rc /nologo /fo LumaTrail.res "%LUMATRAIL_SRC%\LumaTrail.rc" || exit /b 1
cl %OPTS% "%LUMATRAIL_SRC%\LumaTrail.cpp" LumaTrail.res /Fe:LumaTrail.exe /link /subsystem:windows /guard:cf /manifest:embed /manifestinput:"%LUMATRAIL_SRC%\LumaTrail.manifest" || exit /b 1
exit /b 0
