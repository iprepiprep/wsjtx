@echo off
rem Starts a program from the build folder (default wsjtx.exe) with the runtime
rem DLLs of the toolchain under tools\ first on PATH. Without this, Windows
rem picks up an older libstdc++-6.dll from elsewhere on PATH and reports
rem "Entry Point Not Found". PATH is changed for this process only.
rem Usage: run.bat                       (wsjtx.exe)
rem        run.bat wsjtx.exe --rig-name test
rem        run.bat rig.exe --list-rigs
setlocal
set "ROOT=%~dp0"
set "PATH=%ROOT%tools\msys64\ucrt64\bin;%ROOT%tools\hamlib-prefix\bin;%PATH%"
set "EXE=%~1"
if "%EXE%"=="" set "EXE=wsjtx.exe"
shift
set "ARGS="
:collect
if "%~1"=="" goto run
set ARGS=%ARGS% %1
shift
goto collect
:run
rem The current folder is left as it is, so a file named in the arguments
rem (for example --settings rig-dummy.ini) is found where you typed the command.
if /i "%EXE%"=="rig.exe" (
  "%ROOT%build\%EXE%" %ARGS%
) else (
  start "" "%ROOT%build\%EXE%" %ARGS%
)
