@echo off
rem Run from a TrustedInstaller command prompt. Take a VM snapshot first.
cd /d "%~dp0"
if not exist AuthUX.dll (echo AuthUX.dll is not next to this script & exit /b 1)
rem This DLL is built for 64-bit Windows 10 2004 to 22H2 only. Any other version
rem could be left with no way to sign in.
set "ARCH=%PROCESSOR_ARCHITECTURE%"
if defined PROCESSOR_ARCHITEW6432 set "ARCH=%PROCESSOR_ARCHITEW6432%"
if /i not "%ARCH%"=="AMD64" (echo Not installed: 64-bit x86 Windows is required. & exit /b 1)
set "BUILD="
for /f "tokens=3" %%b in ('reg query "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion" /v CurrentBuildNumber') do set "BUILD=%%b"
if not defined BUILD (echo Not installed: the Windows build number could not be read. & exit /b 1)
if %BUILD% LSS 19041 goto :unsupported
if %BUILD% GTR 19045 goto :unsupported
copy /y AuthUX.dll "%SystemRoot%\System32\AuthUX.dll" || goto :failed
reg add "HKLM\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.LogonUX" /v DllPath /t REG_SZ /d "%SystemRoot%\System32\AuthUX.dll" /f || goto :failed
reg add "HKLM\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.LockScreenHost" /v DllPath /t REG_SZ /d "%SystemRoot%\System32\AuthUX.dll" /f || goto :failed
echo Installed. Press Ctrl+Alt+Del to test before signing out.
exit /b 0
:unsupported
echo Not installed: Windows build %BUILD% is not supported. Builds 19041 to 19045 are.
exit /b 1
:failed
echo Failed. Run uninstall.cmd before signing out.
exit /b 1
