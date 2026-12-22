@echo off
rem Builds saved_outfits.asi. Needs Visual Studio 2022 (C++ desktop tools, x64).
where cl >nul 2>nul || call "%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
cl /nologo /W3 /O2 /EHa /LD /MT /utf-8 /D_CRT_SECURE_NO_WARNINGS saved_outfits.cpp /Fe:saved_outfits.asi kernel32.lib user32.lib || exit /b 1
del saved_outfits.obj saved_outfits.exp saved_outfits.lib 2>nul
