@echo off
rem build_dump.cmd SRC OUT.exe: builds art_dump.cpp against SRC\game\terminal_art.cpp
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
set S=%~1
set E=%S%
"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\Llvm\x64\bin\clang-cl.exe" /nologo /std:c++20 /O2 /EHsc /I "%E%" /I "%S%" "%~dp0art_dump.cpp" "%E%\game\terminal_art.cpp" "%S%\game\gadget_art.cpp" "%S%\d3d\strokes.cpp" /Fe:"%~2"
