@echo off
rem Builds and runs the core tests. Needs Visual Studio 2022 with C++.
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -products * -version [17^,18^) -latest -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d %~dp0
if not exist build mkdir build
cl /nologo /std:c++20 /EHsc /W4 /WX /O2 /MD /Fobuild\ /Febuild\core_tests.exe tests\core_tests.cpp core\session.cpp core\udp.cpp && build\core_tests.exe
