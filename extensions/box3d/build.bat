@echo off
setlocal
rem Called by the root build with the MSVC environment and extension flags.
rem Visual C++ 2008 has no C11, so Box3D (BubbleRT\box3d-lite) and the extension are compiled as C++. Without
rem SSE, it runs on any processor. /fp:strict is for the results that Box3D gives elsewhere.
set "B3=%SRC%\box3d-lite"
set "BOBJ=%OBJ%\box3d"
set "DEST=%OUT%\extensions\box3d"
if not exist "%BOBJ%" mkdir "%BOBJ%"
if not exist "%DEST%\bin" mkdir "%DEST%\bin"
set "BFLAGS=%EXTFLAGS:/LD =%"
set "BFLAGS=%BFLAGS:/TC=/TP%"
set BFLAGS=%BFLAGS% /c /EHsc /fp:strict /fp:except- /wd4800 /DBOX3D_DISABLE_SIMD /I"%B3%\include" /I"%B3%\src" /I"%B3%\vc2008"
pushd "%BOBJ%" || exit /b 1
cl %BFLAGS% /MP "%B3%\src\*.c" "%~dp0box3d_ext.c" >box3d.log
if errorlevel 1 (type box3d.log & popd & exit /b 1)
findstr /R /C:"warning C" box3d.log
link /nologo /dll /dynamicbase /nxcompat /out:bubblert_box3d.dll *.obj >link.log
if errorlevel 1 (type link.log & popd & exit /b 1)
copy /y bubblert_box3d.dll "%DEST%\bin\" >nul && copy /y "%~dp0box3d.fzext" "%DEST%\" >nul && copy /y "%B3%\LICENSE" "%DEST%\LICENSE" >nul
if errorlevel 1 (popd & exit /b 1)
popd
exit /b 0
