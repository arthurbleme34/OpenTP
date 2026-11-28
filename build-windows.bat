@echo off
rem Compile OpenTP sous Windows (64 bits), avec MSYS2 (gcc UCRT64, CMake, SDL2, SDL2_ttf).
rem Resultat : dist\OpenTP-win64\OpenTP.exe (+ DLL). Aucune donnee du jeu n'est incluse.
rem Premiere fois : installer MSYS2 (https://www.msys2.org ou : winget install MSYS2.MSYS2),
rem le script installe ensuite tout seul les paquets qu'il lui faut.
setlocal
cd /d "%~dp0"
if "%MSYS2_ROOT%"=="" set "MSYS2_ROOT=C:\msys64"
if not exist "%MSYS2_ROOT%\usr\bin\bash.exe" (
    echo MSYS2 introuvable dans %MSYS2_ROOT%.
    echo Installe-le : winget install MSYS2.MSYS2   ^(ou https://www.msys2.org^)
    echo Autre dossier : set MSYS2_ROOT=D:\chemin\msys64 puis relance ce script.
    exit /b 1
)
set MSYSTEM=UCRT64
set CHERE_INVOKING=1
"%MSYS2_ROOT%\usr\bin\bash.exe" -lc "sh tools/build-msys2.sh"
if errorlevel 1 exit /b 1
echo.
echo Lance dist\OpenTP-win64\OpenTP.exe : au premier lancement, montre le dossier de ta copie de Theme Park.
