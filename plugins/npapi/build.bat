@echo off
setlocal
rem Called by the root build.bat, with its compiler and settings, once the runtime is built. Builds
rem build\npapi: npBubbleRT.dll for 32-bit browsers, npBubbleRT64.dll for 64-bit ones, and the BubbleRT
rem folder with a copy of the runtime, which both use.
rem
rem The headers are the NPAPI SDK's (https://github.com/projg2/npapi-sdk): %NPAPI_SDK%, or npapi-sdk next
rem to BubbleRT or in the user's folder. Visual C++ 2008's compiler makes the 32-bit plugin. The 64-bit one
rem needs a newer Visual Studio with C++, and is left out without it.
set "NPAPI_DIR=%~dp0"
set NPAPI_HEADERS=
if exist "%USERPROFILE%\npapi-sdk\headers\npfunctions.h" set "NPAPI_HEADERS=%USERPROFILE%\npapi-sdk\headers"
if exist "%ROOT%..\npapi-sdk\headers\npfunctions.h" set "NPAPI_HEADERS=%ROOT%..\npapi-sdk\headers"
if defined NPAPI_SDK if exist "%NPAPI_SDK%\headers\npfunctions.h" set "NPAPI_HEADERS=%NPAPI_SDK%\headers"
if not defined NPAPI_HEADERS (
	echo No NPAPI SDK, so the browser plugin is left out. See NPAPI_SDK in plugins\npapi\build.bat.
	exit /b 0
)

set "RUNTIME=%OUT%\npapi\BubbleRT"
if not exist "%RUNTIME%" mkdir "%RUNTIME%"
copy /y "%OUT%\BubbleRT.exe" "%RUNTIME%\" >nul
if errorlevel 1 (echo Cannot replace %RUNTIME%\BubbleRT.exe. Is an app running in a browser? & exit /b 1)
if exist "%OUT%\fizzle.lua" copy /y "%OUT%\fizzle.lua" "%RUNTIME%\" >nul
xcopy /e /i /q /y "%OUT%\libraries" "%RUNTIME%\libraries" >nul
if errorlevel 1 exit /b 1
xcopy /e /i /q /y "%OUT%\extensions" "%RUNTIME%\extensions" >nul
if errorlevel 1 exit /b 1

call "%~dp0compile.bat" npBubbleRT "%OBJ%\npapi" X86
if errorlevel 1 exit /b 1

set VCVARS=
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" for /f "usebackq delims=" %%d in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VCVARS=%%d\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS (
	echo No 64-bit compiler, so there is no plugin for 64-bit browsers.
	exit /b 0
)
rem Without what the other compiler set, which vcvars64.bat would keep.
for %%v in (INCLUDE LIB LIBPATH VSINSTALLDIR VCINSTALLDIR DevEnvDir FrameworkDir FrameworkVersion Framework35Version WindowsSdkDir) do set %%v=
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
rem What it returns says nothing; a compiler of the wrong kind fails to link.
call "%VCVARS%" >nul
call "%~dp0compile.bat" npBubbleRT64 "%OBJ%\npapi64" X64
exit /b %errorlevel%
