@echo off
setlocal
rem Called by the root build with the MSVC environment and extension flags.
rem d3d9.dll and the OpenGL ES DLLs are loaded at run time, so only system libraries are linked.
set "ROBJ=%OBJ%\renderer"
set "DEST=%OUT%\extensions\renderer"
if not exist "%ROBJ%" mkdir "%ROBJ%"
if not exist "%DEST%\bin" mkdir "%DEST%\bin"
pushd "%ROBJ%" || exit /b 1
cl %EXTFLAGS% /D_WIN32_WINNT=0x0500 /DWINVER=0x0500 /Febubblert_renderer.dll "%~dp0renderer.c" "%~dp0rd_win32.c" "%~dp0rd_gl.c" "%~dp0rd_d3d9.c" "%~dp0rd_font.c" /link /dynamicbase /nxcompat user32.lib gdi32.lib advapi32.lib opengl32.lib winmm.lib >renderer.log
if errorlevel 1 (type renderer.log & popd & exit /b 1)
findstr /R /C:"warning C" renderer.log
copy /y bubblert_renderer.dll "%DEST%\bin\" >nul && copy /y "%~dp0renderer.fzext" "%DEST%\" >nul
if errorlevel 1 (popd & exit /b 1)
popd
exit /b 0
