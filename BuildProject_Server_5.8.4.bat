@echo off
setlocal

:: The launcher engine cannot build Server targets, so this uses the source-built engine.
:: That engine is shared with another project whose editor may be running.
:: The editor step shares engine binaries with that project, like any project on a source engine:
:: alternating builds rewrite the engine module manifests (bookkeeping, no compile) and may rebuild
:: engine plugins only this project uses. The editor target matches the other project's build
:: environment, so the shared engine modules themselves are not recompiled.
::   -NoHotReloadFromIDE  skips the Live Coding guard, which keys on the shared editor exe path,
::                        and never hot-reloads into another project's running editor.
:: The engine only ships a DebugGame editor exe, so the cooking editor is built as DebugGame.
set "ENGINE_PATH=D:\EpicGames\UE5.8.4"
set "PROJECT_PATH=%~dp0BreachTest.uproject"
set "PROJECT_NAME=BreachTest"

call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 goto BuildFailed

echo ============================================================
echo Starting Build for %PROJECT_NAME% (Editor DebugGame, Server Development Win64)
echo Engine Path: %ENGINE_PATH%
echo ============================================================

:: The server's unique environment writes nothing under the engine; -NoEngineChanges enforces it.
call "%ENGINE_PATH%\Engine\Build\BatchFiles\Build.bat" %PROJECT_NAME%Server Win64 Development -Project="%PROJECT_PATH%" -WaitMutex -NoEngineChanges
if errorlevel 1 goto BuildFailed

call "%ENGINE_PATH%\Engine\Build\BatchFiles\Build.bat" %PROJECT_NAME%Editor Win64 DebugGame -Project="%PROJECT_PATH%" -WaitMutex -NoHotReloadFromIDE
if errorlevel 1 goto BuildFailed

echo.
echo ============================================================
echo SUCCESS: Editor and Server builds completed successfully!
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
