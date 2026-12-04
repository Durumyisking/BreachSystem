@echo off
setlocal

:: The launcher engine cannot build Client targets, so this uses the source-built engine.
:: That engine is shared with another project whose editor may be running.
:: The client's unique environment compiles the engine under this project and writes nothing under the engine;
:: -NoEngineChanges enforces it. The first build compiles the whole engine for the client and takes a while.
set "ENGINE_PATH=D:\EpicGames\UE5.8.4"
set "PROJECT_PATH=%~dp0BreachTest.uproject"
set "PROJECT_NAME=BreachTest"

call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 goto BuildFailed

echo ============================================================
echo Starting Build for %PROJECT_NAME% (Client Development Win64)
echo Engine Path: %ENGINE_PATH%
echo ============================================================

call "%ENGINE_PATH%\Engine\Build\BatchFiles\Build.bat" %PROJECT_NAME%Client Win64 Development -Project="%PROJECT_PATH%" -WaitMutex -NoEngineChanges
if errorlevel 1 goto BuildFailed

echo.
echo ============================================================
echo SUCCESS: Client build completed successfully!
echo ============================================================
pause
exit /b 0

:BuildFailed
set "BUILD_EXIT_CODE=%ERRORLEVEL%"
echo.
echo ============================================================
echo ERROR: Build failed with error code %BUILD_EXIT_CODE%.
echo ============================================================
pause
exit /b %BUILD_EXIT_CODE%
