@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
if not exist "%~dp0build" mkdir "%~dp0build"
cl /nologo /std:c++20 /O2 /MT /EHa /LD /W3 "%~dp0version_v3.cpp" /Fe:"%~dp0build\version_v3.dll" /Fo:"%~dp0build\version_v3.obj" /link /DEF:"%~dp0version.def" /IMPLIB:"%~dp0build\version_v3.lib" /OPT:REF /OPT:ICF d3d12.lib
if errorlevel 1 exit /b 1
echo [OK] Built %~dp0build\version_v3.dll
dir "%~dp0build\version_v3.dll"
