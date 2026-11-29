@echo off
rem Run from a TrustedInstaller command prompt. Take a VM snapshot first.
cd /d "%~dp0"
if not exist AuthUX.dll (echo AuthUX.dll is not next to this script & exit /b 1)
copy /y AuthUX.dll "%SystemRoot%\System32\AuthUX.dll" || goto :failed
reg add "HKLM\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.LogonUX" /v DllPath /t REG_SZ /d "%SystemRoot%\System32\AuthUX.dll" /f || goto :failed
reg add "HKLM\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.LockScreenHost" /v DllPath /t REG_SZ /d "%SystemRoot%\System32\AuthUX.dll" /f || goto :failed
echo Installed. Press Ctrl+Alt+Del to test before signing out.
exit /b 0
:failed
echo Failed. Run uninstall.cmd before signing out.
exit /b 1
