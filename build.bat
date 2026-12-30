@echo off
rem Builds BubbleRT.exe and the tests with Visual C++ 2008 (or any later MSVC) from the
rem command line. Output goes to build\. Lua is compiled as C++ (/TP) so Lua errors unwind
rem C++ destructors.
rem
rem   build.bat          release build
rem   build.bat debug    debug build
rem   build.bat test     release build, then run the tests

setlocal
set ROOT=%~dp0
set SRC=%ROOT%BubbleRT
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
if not exist "%OBJ%\scene" mkdir "%OBJ%\scene"
if not exist "%OBJ%\project" mkdir "%OBJ%\project"
if not exist "%OBJ%\io" mkdir "%OBJ%\io"
if not exist "%OBJ%\extension" mkdir "%OBJ%\extension"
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
echo Compiling extension...
cl %CFLAGS% /Fo"%OBJ%\extension\\" "%SRC%\extension\*.cpp" | findstr /V /R /C:"^[a-zA-Z_0-9]*\.cpp$"
if not exist "%OBJ%\extension\native_extension.obj" exit /b 1
echo Compiling scene...
cl %CFLAGS% /Fo"%OBJ%\scene\\" "%SRC%\scene\*.cpp" | findstr /V /R /C:"^[a-zA-Z_0-9]*\.cpp$"
if not exist "%OBJ%\scene\widgets.obj" exit /b 1
echo Compiling project...
cl %CFLAGS% /Fo"%OBJ%\project\\" "%SRC%\project\*.cpp" | findstr /V /R /C:"^[a-zA-Z_0-9]*\.cpp$"
if not exist "%OBJ%\project\project.obj" exit /b 1
cl %CFLAGS% /Fo"%OBJ%\main\\" "%SRC%\main.cpp" "%ROOT%tests\test_main.cpp" | findstr /V /R /C:"^[a-zA-Z_0-9]*\.cpp$"
if not exist "%OBJ%\main\main.obj" exit /b 1

rc /fo"%OBJ%\main\main.res" "%SRC%\main.rc" >"%OBJ%\main\rc.log"
if errorlevel 1 (type "%OBJ%\main\rc.log" & exit /b 1)

echo Linking...
lib /nologo /out:"%OBJ%\bubblert.lib" "%OBJ%\lua\*.obj" "%OBJ%\core\*.obj" "%OBJ%\script\*.obj" "%OBJ%\io\*.obj" "%OBJ%\extension\*.obj" "%OBJ%\scene\*.obj" "%OBJ%\project\*.obj"
if errorlevel 1 exit /b 1
rem Windows only starts programs that can be moved and have no executable data in the browser plugin's sandbox.
link /nologo %LFLAGS% /dynamicbase /nxcompat /subsystem:console /out:"%OUT%\BubbleRT.exe" "%OBJ%\main\main.obj" "%OBJ%\main\main.res" "%OBJ%\bubblert.lib"
if errorlevel 1 exit /b 1
link /nologo %LFLAGS% /subsystem:console /out:"%OUT%\bubblert_tests.exe" "%OBJ%\main\test_main.obj" "%OBJ%\bubblert.lib"
if errorlevel 1 exit /b 1

rem The fizzle compiler, from the fizzle repository next to this one, if it is there and newer.
if exist "%ROOT%..\fizzle\bin\fizzle.lua" xcopy /d /y "%ROOT%..\fizzle\bin\fizzle.lua" "%OUT%\" >nul

rem The core fizzle library (lib\bubblert), installed where every app and build finds it.
if not exist "%OUT%\libraries" mkdir "%OUT%\libraries"
"%OUT%\BubbleRT.exe" build "%ROOT%lib\bubblert\bubblert.fzproj" -o "%OUT%\libraries\bubblert.fzl"
if errorlevel 1 (echo Building the bubblert library failed. & exit /b 1)

rem The sample native extension (tests\extensions\sample), plain C against bubblert_extension.h:
rem test_extensions\sample is loaded by the tests as an installed extension, and sample_pkg.dll
rem (its classes named Pkg...) goes into a test app package.
set EXTOUT=%OUT%\test_extensions
if not exist "%EXTOUT%\sample\bin" mkdir "%EXTOUT%\sample\bin"
if not exist "%OBJ%\sample" mkdir "%OBJ%\sample"
set EXTFLAGS=/nologo /LD /W3 /TC /D_CRT_SECURE_NO_WARNINGS /I"%SRC%\extension"
if "%MODE%"=="debug" (set EXTFLAGS=%EXTFLAGS% /Od /MTd /D_DEBUG) else (set EXTFLAGS=%EXTFLAGS% /O2 /MT /DNDEBUG)
cl %EXTFLAGS% /Fo"%OBJ%\sample\\" /Fe"%EXTOUT%\sample\bin\sample.dll" "%ROOT%tests\extensions\sample\sample.c" >"%OBJ%\sample.log"
if errorlevel 1 (type "%OBJ%\sample.log" & exit /b 1)
cl %EXTFLAGS% /DSAMPLE_PREFIX=\"Pkg\" /Fo"%OBJ%\sample\\" /Fe"%EXTOUT%\sample_pkg.dll" "%ROOT%tests\extensions\sample\sample.c" >"%OBJ%\sample.log"
if errorlevel 1 (type "%OBJ%\sample.log" & exit /b 1)
copy /y "%ROOT%tests\extensions\sample\sample.fzext" "%EXTOUT%\sample\sample.fzext" >nul

echo Building SDL 1.2 extension...
call "%ROOT%extensions\sdl12\build.bat"
if errorlevel 1 exit /b 1

echo Building Renderer extension...
call "%ROOT%extensions\renderer\build.bat"
if errorlevel 1 exit /b 1

echo Building Box3D extension...
call "%ROOT%extensions\box3d\build.bat"
if errorlevel 1 exit /b 1

echo Building the browser plugin...
call "%ROOT%plugins\npapi\build.bat"
if errorlevel 1 exit /b 1

echo Built %OUT%\BubbleRT.exe

if /i "%1"=="test" (
	"%OUT%\bubblert_tests.exe" "%ROOT%tests"
	if errorlevel 1 exit /b 1
	set "SDL_VIDEODRIVER=dummy"
	set "SDL_AUDIODRIVER=dummy"
	set "BUBBLERT_EXTENSIONS=%OUT%\extensions"
	"%OUT%\BubbleRT.exe" "%ROOT%tests\extensions\sdl12.lua"
	if errorlevel 1 exit /b 1
	"%OUT%\BubbleRT.exe" "%ROOT%tests\extensions\renderer.lua"
	if errorlevel 1 exit /b 1
	"%OUT%\BubbleRT.exe" "%ROOT%tests\extensions\ui_windows.lua"
	if errorlevel 1 exit /b 1
	"%OUT%\BubbleRT.exe" build "%ROOT%tests\extensions\scene\scene.fzproj" -o "%OUT%\test-output\scene.fzx" >nul
	if errorlevel 1 exit /b 1
	"%OUT%\BubbleRT.exe" run "%OUT%\test-output\scene.fzx"
	if errorlevel 1 exit /b 1
	"%OUT%\BubbleRT.exe" build "%ROOT%tests\extensions\physics\physics.fzproj" -o "%OUT%\test-output\physics.fzx" >nul
	if errorlevel 1 exit /b 1
	"%OUT%\BubbleRT.exe" run "%OUT%\test-output\physics.fzx"
	if errorlevel 1 exit /b 1
	rem The browser plugin's side of an app, without a browser. The app is given a file and a folder that
	rem it must not get at. AppContainers, which it needs, came with Windows 8.
	if exist "%OBJ%\npapi\test_player.exe" for %%t in (sandbox input) do (
		"%OUT%\BubbleRT.exe" build "%ROOT%plugins\npapi\test\%%t\%%t.fzproj" -o "%OUT%\npapi\%%t.fzx" >nul
		"%OBJ%\npapi\test_player.exe" "%OUT%\npapi\BubbleRT" "%OUT%\npapi\%%t.fzx" "%OUT%\npapi\%%t.bmp" 6 -- "%ROOT%README.md" "%OUT%"
		if errorlevel 1 exit /b 1
	)
)
exit /b 0
