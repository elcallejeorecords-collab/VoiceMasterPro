@echo off
cd /d "%~dp0"
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 || goto :error
cmake --build build --config Release --parallel || goto :error
echo.
echo Compilacion terminada. Resultado en build\VoiceMasterPro_artefacts\Release
pause
exit /b 0
:error
echo.
echo Fallo la compilacion. Revise el primer mensaje de error de arriba.
pause
exit /b 1
