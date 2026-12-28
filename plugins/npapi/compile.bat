@echo off
setlocal
rem Called by build.bat here, with a compiler's environment: compile.bat <plugin DLL name> <object folder> <X86 or X64>
if not exist "%~2" mkdir "%~2"
pushd "%~2" || exit /b 1
set FLAGS=/nologo /EHsc /W3 /TP /O2 /MT /DNDEBUG /DWIN32 /DNOMINMAX /D_WIN32_WINNT=0x0600 /DWINVER=0x0600 /D_CRT_SECURE_NO_WARNINGS /D_CRT_NON_CONFORMING_SWPRINTFS
set FLAGS=%FLAGS% /I"%NPAPI_HEADERS%" /I"%~dp0." /I"%SRC%\extension"
set LIBS=user32.lib gdi32.lib advapi32.lib msimg32.lib
echo #define PLUGIN_FILE "%~1.dll">plugin.rc
echo #include "%NPAPI_DIR:\=/%npapi_win32.rc">>plugin.rc
rc /fo plugin.res plugin.rc >plugin.log
if errorlevel 1 (type plugin.log & popd & exit /b 1)
cl %FLAGS% /LD /Fe"%~1.dll" "%~dp0npapi_win32.cpp" "%~dp0player_win32.cpp" /link /machine:%~3 /dynamicbase /nxcompat plugin.res /def:"%~dp0npapi_win32.def" %LIBS% >plugin.log
if errorlevel 1 (type plugin.log & popd & exit /b 1)
findstr /R /C:"warning [CL]" plugin.log
cl %FLAGS% /Fe"test_player.exe" "%~dp0test\test_player_win32.cpp" "%~dp0player_win32.cpp" /link /machine:%~3 %LIBS% >test.log
if errorlevel 1 (type test.log & popd & exit /b 1)
copy /y "%~1.dll" "%OUT%\npapi\" >nul
if errorlevel 1 (echo Cannot replace %~1.dll. Is a browser using it? & popd & exit /b 1)
popd
exit /b 0
