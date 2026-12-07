@echo off
setlocal
cd /d "%~dp0"
set "cmakeExe=cmake.exe"
where cmake.exe >nul 2>nul && goto configure

set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%vswhere%" goto missing
for /f "usebackq delims=" %%I in (`call "%vswhere%" -latest -products * -version "[17.0,18.0)" -find Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`) do set "cmakeExe=%%I"
if not exist "%cmakeExe%" goto missing

:configure
"%cmakeExe%" --preset windows %*
if errorlevel 1 exit /b %errorlevel%
"%cmakeExe%" --build --preset release --parallel
exit /b %errorlevel%

:missing
echo CMake 3.21+ required. 1>&2
exit /b 1
