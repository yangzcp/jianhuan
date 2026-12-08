@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++20 /EHsc /O2 /MT /utf-8 /I "%~dp0..\.deps\vcpkg\x64-windows-static\include" "%~dp0build_s2t.cpp" /Fe:"%~dp0..\build\build_s2t.exe" /Fo:"%~dp0..\build\setup\\" /link "%~dp0..\.deps\vcpkg\x64-windows-static\lib\opencc.lib" "%~dp0..\.deps\vcpkg\x64-windows-static\lib\marisa.lib"
if errorlevel 1 exit /b 1
"%~dp0..\build\build_s2t.exe" "%~dp0..\.deps\vcpkg\x64-windows-static\share\opencc" "%~dp0..\data\jianhuan_s2t.txt" "%~dp0..\data\jianhuan_code.txt"