@echo off
rem Builds WSJT-X with the toolchain under tools\ (portable MSYS2 UCRT64).
rem PATH is changed for this process only; nothing system-wide is touched.
rem
rem Usage: build.bat                 build everything (configures first if needed)
rem        build.bat wsjtx rig       build only the named targets
rem        build.bat test            build everything, then run the tests
rem        build.bat install         build everything, then install into build\install
rem        build.bat configure       run the CMake configure step again
rem
rem Feature flags (all ON by default) can be changed with, for example:
rem        set CMAKE_EXTRA=-DFEATURE_AUTO_ATU=OFF
rem        build.bat configure
rem
rem Close any WSJT-X started from the build folder first: Windows cannot
rem replace wsjtx.exe while it is running.
setlocal
set "ROOT=%~dp0"
set "MSYS=%ROOT%tools\msys64"
if not exist "%MSYS%\usr\bin\bash.exe" (
  echo build.bat: toolchain not found at %MSYS%
  exit /b 1
)
set "PATH=%MSYS%\usr\bin;C:\Windows\System32;C:\Windows"
set MSYSTEM=UCRT64
set CHERE_INVOKING=1
set "WSJTX_BUILD_ARGS=%*"
cd /d "%ROOT%"
"%MSYS%\usr\bin\bash.exe" -lc "./tools/build.sh $WSJTX_BUILD_ARGS"
exit /b %ERRORLEVEL%
