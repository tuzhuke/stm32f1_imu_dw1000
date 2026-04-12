@echo off
setlocal

REM ============================================================
REM Sequential Keil build script for both STM32 projects
REM 1. Build STM32F1 project
REM 2. Build STM32F4 project
REM Logs are written to each project's .vscode directory
REM ============================================================

set "ROOT=E:\51UWB_F1_DW1000_IMU\BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0"
set "KEIL_PATH=D:\Keil_v5\UV4\UV4.exe"

set "F1_PROJ=%ROOT%\STM32F1_UWB\MDK-ARM\51UWB_F1.uvprojx"
set "F1_TARGET=51UWB_F1"
set "F1_LOG_DIR=%ROOT%\STM32F1_UWB\MDK-ARM\.vscode"
set "F1_LOG=%F1_LOG_DIR%\uv4_f1.log"

set "F4_PROJ=%ROOT%\STM32F4_UWB_PA\MDK-ARM\STM32F4_UWB.uvprojx"
set "F4_TARGET=STM32F4_UWB"
set "F4_LOG_DIR=%ROOT%\STM32F4_UWB_PA\MDK-ARM\.vscode"
set "F4_LOG=%F4_LOG_DIR%\uv4_f4.log"

if not exist "%KEIL_PATH%" (
    echo ERROR: UV4.exe not found: "%KEIL_PATH%"
    exit /b 1
)

if not exist "%F1_PROJ%" (
    echo ERROR: STM32F1 project not found: "%F1_PROJ%"
    exit /b 1
)

if not exist "%F4_PROJ%" (
    echo ERROR: STM32F4 project not found: "%F4_PROJ%"
    exit /b 1
)

if not exist "%F1_LOG_DIR%" mkdir "%F1_LOG_DIR%"
if not exist "%F4_LOG_DIR%" mkdir "%F4_LOG_DIR%"

call :build_one "STM32F1" "%F1_PROJ%" "%F1_TARGET%" "%F1_LOG%"
if errorlevel 1 exit /b 1

call :build_one "STM32F4" "%F4_PROJ%" "%F4_TARGET%" "%F4_LOG%"
if errorlevel 1 exit /b 1

echo.
echo All builds finished successfully.
exit /b 0

:build_one
set "BUILD_NAME=%~1"
set "PROJ_PATH=%~2"
set "TARGET_NAME=%~3"
set "LOG_FILE=%~4"

echo.
echo ============================================================
echo Building %BUILD_NAME%
echo Project: %PROJ_PATH%
echo Target : %TARGET_NAME%
echo Log    : %LOG_FILE%
echo ============================================================
echo. > "%LOG_FILE%"

REM Use Keil CLI build mode.
REM -r  : rebuild target
REM -j0 : use project-configured parallel build setting
REM -t  : select target name
REM -o  : write build log to file
"%KEIL_PATH%" -r "%PROJ_PATH%" -j0 -t "%TARGET_NAME%" -o "%LOG_FILE%"
set "BUILD_RC=%ERRORLEVEL%"

echo.
echo ---------------- Build log for %BUILD_NAME% ----------------
type "%LOG_FILE%"
echo ------------------------------------------------------------

findstr /r /c:"[1-9][0-9]* Error(s)" "%LOG_FILE%" >nul
if not errorlevel 1 (
    echo ERROR: %BUILD_NAME% build log reports build errors.
    exit /b 1
)

findstr /c:"0 Error(s)" "%LOG_FILE%" >nul
if errorlevel 1 (
    echo ERROR: %BUILD_NAME% log does not contain a valid build summary.
    if not "%BUILD_RC%"=="0" (
        echo Keil exit code: %BUILD_RC%
    )
    exit /b 1
)

echo %BUILD_NAME% build completed successfully.
exit /b 0
