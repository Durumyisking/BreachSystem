@echo off
setlocal

:: Cooks and stages the dedicated server for WindowsServer with the shared source engine.
:: Binaries come from BuildProject_Server_5.8.4.bat, so UAT never builds:
::   -skipbuild      no UnrealBuildTool compile of the targets.
::   -nocompileuat   reuse the engine's existing AutomationTool binaries instead of rebuilding them.
:: The engine only ships a DebugGame editor exe, so that editor runs the cook commandlet.
:: Staged as loose cooked files: the engine has no UnrealPak.exe yet. Stripping happens at cook time,
:: so a pak container would not change what the server can read.
:: DefaultGame.ini turns the Zen cooked store off, so the stage folder holds the content and runs on another PC.
set "ENGINE_PATH=D:\EpicGames\UE5.8.4"
set "PROJECT_PATH=%~dp0BreachTest.uproject"
set "COOK_MAP=/Game/Level/LV_Test"

call "%ENGINE_PATH%\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="%PROJECT_PATH%" -noP4 -utf8output ^
    -server -noclient -serverplatform=Win64 -serverconfig=Development ^
    -cook -map=%COOK_MAP% -stage ^
    -skipbuild -nocompileuat -unrealexe="%ENGINE_PATH%\Engine\Binaries\Win64\UnrealEditor-Win64-DebugGame-Cmd.exe"
if errorlevel 1 goto CookFailed

echo.
echo SUCCESS: Server cooked and staged under Saved\StagedBuilds.
exit /b 0

:CookFailed
set "COOK_EXIT_CODE=%ERRORLEVEL%"
echo.
echo ERROR: Cook or stage failed with error code %COOK_EXIT_CODE%.
exit /b %COOK_EXIT_CODE%
