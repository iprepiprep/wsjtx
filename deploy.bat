@echo off
rem Deploys a complete, self-contained WSJT-X build into a target folder - fresh,
rem or updating one in place. Only changed files are copied (robocopy skips
rem identical ones), so a second deploy is fast. Point another PC at the folder
rem (local path, mapped drive or UNC share) and run the program there: it then
rem never locks build\ on this PC, and you can keep building here.
rem
rem   deploy.bat                     ->  \\Desktop-q4ep330\wsjt-dev   (default)
rem   deploy.bat c:\tmp\wsjt
rem   deploy.bat \\otherpc\share\wsjt
rem
rem Before the first deploy run   build.bat install   once: it makes
rem build\install, the complete set of files (Qt, plugins, runtime DLLs, Hamlib,
rem data files). After that   build.bat   followed by   deploy.bat   is enough:
rem the freshly built programs are laid over that set.
rem
rem On the target run  <target>\bin\wsjtx.exe  (remote UI on
rem http://<target-host>:8080/ , its WebSocket on port 2240), or for the PC at
rem the radio  <target>\bin\rig.exe  (radio link on port 2242).
rem Nothing is ever deleted on the target. The only settings file copied is
rem rig-ft10.ini (the radio settings for rig.exe), into <target>\bin.
setlocal
set "ROOT=%~dp0"
set "TARGET=%~1"
if "%TARGET%"=="" set "TARGET=\\Desktop-q4ep330\wsjt-dev"
echo Target: %TARGET%

set "INSTALL=%ROOT%build\install"
set "BUILD=%ROOT%build"
if not exist "%INSTALL%\bin\Qt5Core.dll" (
  echo deploy.bat: build\install is missing or incomplete - run   build.bat install   first
  exit /b 1
)
if not exist "%BUILD%\wsjtx.exe" (
  echo deploy.bat: build\wsjtx.exe not found - run   build.bat   first
  exit /b 1
)

rem The programs that are taken fresh from build\ in step 2.
set "FRESH=wsjtx.exe jt9.exe rig.exe remoteproto.html"
rem /R:1 /W:1 so a locked file (a program running on the target) fails fast
rem instead of being retried for a long time.
set "RC=/R:1 /W:1 /NFL /NDL /NJH /NJS /NC /NS /NP"

if not exist "%TARGET%\" mkdir "%TARGET%" 2>nul
if not exist "%TARGET%\" (
  echo deploy.bat: cannot reach or create "%TARGET%" - is the PC on and the share writable?
  exit /b 1
)
echo Deploying (changed files only) ...

rem 1) The complete set of files, except the programs of step 2.
robocopy "%INSTALL%" "%TARGET%" /E /XF %FRESH% %RC% >nul
if errorlevel 8 (
  echo deploy.bat: failed to copy to "%TARGET%" - is WSJT-X or rig.exe running there? Stop it and retry.
  exit /b 1
)

rem 2) The freshly built programs and the remote UI page. A program that is
rem    running on the target cannot be replaced - stop it first. Unchanged files
rem    are skipped, and names that were not built (feature switched off) too.
robocopy "%BUILD%" "%TARGET%\bin" %FRESH% %RC% >nul
if errorlevel 8 (
  echo deploy.bat: failed to update the programs in "%TARGET%\bin" - is WSJT-X or rig.exe running there? Stop it and retry.
  exit /b 1
)

rem 3) The settings of rig.exe for the radio, beside rig.exe. A copy changed on
rem    the target is replaced when the file here is changed later.
if exist "%ROOT%rig-ft10.ini" (
  robocopy "%ROOT%." "%TARGET%\bin" rig-ft10.ini %RC% >nul
  if errorlevel 8 (
    echo deploy.bat: failed to copy rig-ft10.ini to "%TARGET%\bin".
    exit /b 1
  )
)

echo Done.
echo Run on the target:  "%TARGET%\bin\wsjtx.exe"
echo   remote UI:  http://^<target-host^>:8080/      its WebSocket:  port 2240
echo Or, on the PC at the radio, from "%TARGET%\bin":  rig.exe --settings rig-ft10.ini      radio link:  port 2242
exit /b 0
