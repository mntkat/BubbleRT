@echo off
setlocal
rem Called by the root build with the MSVC environment and extension flags.
set "SDLROOT=%SRC%\SDL-1.2-main"
set "SDLOBJ=%OBJ%\sdl12"
set "DEST=%OUT%\extensions\sdl12"
if not exist "%SDLOBJ%" mkdir "%SDLOBJ%"
if not exist "%DEST%\bin" mkdir "%DEST%\bin"

rem Reuse the bundled Visual C project source list. All outputs stay under build.
pushd "%SDLROOT%\VisualC\SDL" || exit /b 1
(for /f "tokens=2 delims==" %%f in ('findstr "RelativePath=" SDL.vcproj ^| findstr /v "windx5"') do if /i "%%~xf"==".c" echo "%%~ff") >"%SDLOBJ%\sources.rsp"
popd
pushd "%SDLOBJ%" || exit /b 1
cl %EXTFLAGS% /I"%~dp0." /I"%SDLROOT%\include" /D_WINDOWS /D_WIN32_WINNT=0x0500 /FeSDL.dll @sources.rsp "%~dp0sdl_embed_win32.c" /link /dynamicbase /nxcompat user32.lib gdi32.lib winmm.lib advapi32.lib >sdl.log
if errorlevel 1 (type sdl.log & popd & exit /b 1)
cl %EXTFLAGS% /I"%~dp0." /I"%SDLROOT%\include" /Febubblert_sdl12.dll "%~dp0sdl12.c" /link /dynamicbase /nxcompat SDL.lib >extension.log
if errorlevel 1 (type extension.log & popd & exit /b 1)
copy /y SDL.dll "%DEST%\bin\" >nul && copy /y bubblert_sdl12.dll "%DEST%\bin\" >nul && copy /y "%SDLROOT%\COPYING" "%DEST%\COPYING" >nul && copy /y "%~dp0sdl12.fzext" "%DEST%\" >nul
if errorlevel 1 (popd & exit /b 1)
popd
exit /b 0
