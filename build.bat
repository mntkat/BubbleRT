@echo off
rem Builds FizzleRT.exe and the tests with Visual C++ 2008 (or any later MSVC) from the
rem command line. Output goes to build\. Lua is compiled as C++ (/TP) so Lua errors unwind
rem C++ destructors.
rem
rem   build.bat          release build
rem   build.bat debug    debug build
rem   build.bat test     release build, then run the tests

setlocal
set ROOT=%~dp0
set SRC=%ROOT%FizzleRT
set OUT=%ROOT%build

where cl >nul 2>nul
if errorlevel 1 (
	if exist "%VS90COMNTOOLS%vsvars32.bat" (
		call "%VS90COMNTOOLS%vsvars32.bat" >nul
	) else if exist "%ProgramFiles(x86)%\Microsoft Visual Studio 9.0\Common7\Tools\vsvars32.bat" (
		call "%ProgramFiles(x86)%\Microsoft Visual Studio 9.0\Common7\Tools\vsvars32.bat" >nul
	) else if exist "%ProgramFiles%\Microsoft Visual Studio 9.0\Common7\Tools\vsvars32.bat" (
		call "%ProgramFiles%\Microsoft Visual Studio 9.0\Common7\Tools\vsvars32.bat" >nul
	) else (
		echo Cannot find cl.exe or Visual Studio 2008. Run this from a Visual Studio command prompt.
		exit /b 1
	)
)

set MODE=release
if /i "%1"=="debug" set MODE=debug
set CFLAGS=/nologo /c /EHsc /W3 /TP /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX /DWIN32 /D_CONSOLE /DLUAC_STR_SIZE_TYPE=size_t /I"%SRC%\lua5.1.5-main\src"
if "%MODE%"=="debug" (
	set CFLAGS=%CFLAGS% /Od /Zi /MTd /D_DEBUG
	set LFLAGS=/DEBUG
) else (
	set CFLAGS=%CFLAGS% /O2 /MT /DNDEBUG
	set LFLAGS=
)

set OBJ=%OUT%\obj-%MODE%
if not exist "%OBJ%\lua" mkdir "%OBJ%\lua"
if not exist "%OBJ%\core" mkdir "%OBJ%\core"
if not exist "%OBJ%\script" mkdir "%OBJ%\script"
if not exist "%OBJ%\project" mkdir "%OBJ%\project"
if not exist "%OBJ%\io" mkdir "%OBJ%\io"
if not exist "%OBJ%\main" mkdir "%OBJ%\main"

echo Compiling Lua 5.1...
pushd "%SRC%\lua5.1.5-main\src"
set LUASRC=
for %%f in (*.c) do (
	if /i not "%%f"=="lua.c" if /i not "%%f"=="luac.c" if /i not "%%f"=="print.c" call set LUASRC=%%LUASRC%% %%f
)
cl %CFLAGS% /W2 /Fo"%OBJ%\lua\\" %LUASRC% >"%OBJ%\lua.log"
if errorlevel 1 (type "%OBJ%\lua.log" & popd & exit /b 1)
popd

echo Compiling core...
cl %CFLAGS% /Fo"%OBJ%\core\\" "%SRC%\core\*.cpp" | findstr /V /R /C:"^[a-zA-Z_0-9]*\.cpp$"
if not exist "%OBJ%\core\variant.obj" exit /b 1
echo Compiling script...
cl %CFLAGS% /Fo"%OBJ%\script\\" "%SRC%\script\*.cpp" | findstr /V /R /C:"^[a-zA-Z_0-9]*\.cpp$"
if not exist "%OBJ%\script\lua_runtime.obj" exit /b 1
echo Compiling io...
cl %CFLAGS% /Fo"%OBJ%\io\\" "%SRC%\io\*.cpp" | findstr /V /R /C:"^[a-zA-Z_0-9]*\.cpp$"
if not exist "%OBJ%\io\io_manager.obj" exit /b 1
echo Compiling project...
cl %CFLAGS% /Fo"%OBJ%\project\\" "%SRC%\project\*.cpp" | findstr /V /R /C:"^[a-zA-Z_0-9]*\.cpp$"
if not exist "%OBJ%\project\project.obj" exit /b 1
cl %CFLAGS% /Fo"%OBJ%\main\\" "%SRC%\main.cpp" "%ROOT%tests\test_main.cpp" | findstr /V /R /C:"^[a-zA-Z_0-9]*\.cpp$"
if not exist "%OBJ%\main\main.obj" exit /b 1

echo Linking...
lib /nologo /out:"%OBJ%\fizzlert.lib" "%OBJ%\lua\*.obj" "%OBJ%\core\*.obj" "%OBJ%\script\*.obj" "%OBJ%\io\*.obj" "%OBJ%\project\*.obj"
if errorlevel 1 exit /b 1
link /nologo %LFLAGS% /subsystem:console /out:"%OUT%\FizzleRT.exe" "%OBJ%\main\main.obj" "%OBJ%\fizzlert.lib"
if errorlevel 1 exit /b 1
link /nologo %LFLAGS% /subsystem:console /out:"%OUT%\fizzlert_tests.exe" "%OBJ%\main\test_main.obj" "%OBJ%\fizzlert.lib"
if errorlevel 1 exit /b 1

rem The fizzle compiler, from the fizzle repository next to this one, if it is there.
if not exist "%OUT%\fizzle.lua" if exist "%ROOT%..\fizzle\bin\fizzle.lua" copy /y "%ROOT%..\fizzle\bin\fizzle.lua" "%OUT%\fizzle.lua" >nul

rem The core fizzle library (lib\fizzlert), installed where every app and build finds it.
if not exist "%OUT%\libraries" mkdir "%OUT%\libraries"
"%OUT%\FizzleRT.exe" build "%ROOT%lib\fizzlert\fizzlert.fzproj" -o "%OUT%\libraries\fizzlert.fzl"
if errorlevel 1 (echo Building the fizzlert library failed. & exit /b 1)

echo Built %OUT%\FizzleRT.exe

if /i "%1"=="test" (
	"%OUT%\fizzlert_tests.exe" "%ROOT%tests"
	if errorlevel 1 exit /b 1
)
exit /b 0
