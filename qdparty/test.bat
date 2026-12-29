@echo off
rem Builds and runs the core tests. Needs Visual Studio 2022 with C++.
call "%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d %~dp0
if not exist build mkdir build
cl /nologo /std:c++20 /EHsc /W4 /WX /O2 /MD /Fobuild\ /Febuild\core_tests.exe tests\core_tests.cpp core\session.cpp core\udp.cpp && build\core_tests.exe
