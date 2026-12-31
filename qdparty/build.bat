@echo off
rem Builds build\main.dll. Set QDP_DEPS to the folder with RE-UE4SS (v4.0.0) and probe\ (see README), and
rem QDP_UE4SS_DLL to the installed UE4SS.dll the mod will run with.
setlocal enabledelayedexpansion
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -products * -version [17^,18^) -latest -property installationPath`) do set "VS=%%i"
call "!VS!\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d %~dp0
if not exist build mkdir build
if not defined QDP_DEPS set QDP_DEPS=%~dp0..\..\deps
for %%i in ("%QDP_DEPS%") do set QDP_DEPS=%%~fi
if not defined QDP_UE4SS_DLL set "QDP_UE4SS_DLL=%ProgramFiles(x86)%\Steam\steamapps\common\QueensDomain\QueensDomain\Binaries\Win64\ue4ss\UE4SS.dll"
python -I ..\re\tools\gen_def.py "%QDP_UE4SS_DLL%" build\UE4SS.def || exit /b 1
lib /nologo /def:build\UE4SS.def /machine:x64 /out:build\UE4SS.lib >nul || exit /b 1
set R=%QDP_DEPS%\RE-UE4SS
set T=%QDP_DEPS%\probe
set INC=/I%R%\UE4SS\include /I%R%\UE4SS\generated_include /I%R%\deps\first\Unreal\generated_include /I%R%\deps\first\Unreal\include\Unreal /I%R%\deps\first\Unreal\include\Unreal\Core
for /d %%d in (%R%\deps\first\*) do set INC=!INC! /I%%d\include
set INC=%INC% /I%T%\fmt\include /I%T%\imgui /I%T%\ImGuiColorTextEdit /I%T%\IconFontCppHeaders /I%T%\glaze\include /I%T%\zydis\include /I%T%\zydis\dependencies\zycore\include /I%T%\PolyHook_2_0
set DEF=/D_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR /DUE_GAME /DUE_BUILD_SHIPPING /DPLATFORM_WINDOWS /DPLATFORM_MICROSOFT /DOVERRIDE_PLATFORM_HEADER_NAME=Windows /DUBT_COMPILED_PLATFORM=Win64 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DZYDIS_STATIC_BUILD /DZYCORE_STATIC_BUILD /DFMT_HEADER_ONLY=1 /DWIN32_LEAN_AND_MEAN /DNOMINMAX
if defined QDP_DEV set DEF=%DEF% /DQDP_DEV
cl /nologo /experimental:deterministic /pathmap:%QDP_DEPS%=deps /std:c++latest /EHsc /MD /O2 /W3 /wd4005 /wd4251 /wd4068 /Zc:inline /Zc:strictStrings /Zc:preprocessor /Gy /utf-8 /bigobj /MP %DEF% %INC% /Fobuild\ /LD mod\main.cpp mod\game.cpp mod\throws.cpp mod\party.cpp mod\bosses.cpp mod\effects.cpp mod\beams.cpp mod\trials.cpp mod\saves.cpp mod\steam.cpp mod\dissect.cpp core\session.cpp core\udp.cpp /Fe:build\main.dll build\UE4SS.lib user32.lib /link /MAP:build\main.map
