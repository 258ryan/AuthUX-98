@echo off
rem Restores the Windows logon screen. Run from a TrustedInstaller command prompt.
reg add "HKLM\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.LogonUX" /v DllPath /t REG_SZ /d "%SystemRoot%\system32\Windows.UI.Logon.dll" /f || goto :failed
reg add "HKLM\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.LockScreenHost" /v DllPath /t REG_SZ /d "%SystemRoot%\system32\logoncontroller.dll" /f || goto :failed
echo Restored the Windows logon screen.
exit /b 0
:failed
echo Failed. Check that this prompt runs as TrustedInstaller.
exit /b 1
