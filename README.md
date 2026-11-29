# AuthUX 98

A Windows 98 SE styled logon screen for Windows 10: a teal desktop with a grey
**Welcome to Windows** dialog.

> **This replaces the Windows logon screen and is untested. A fault can lock you
> out. Use a virtual machine, take a snapshot first, and disable BitLocker.**

## What it is

This restyles a DirectUI logon screen. It is not `msgina.dll`, which Windows 10
no longer loads. You still pick a user and then type the password.

## Install

1. Download `AuthUX98-VB-x64` from the latest successful run under **Actions**.
   It is built for Windows 10 2004 to 22H2, 64-bit.
2. Take a snapshot.
3. Open a command prompt as TrustedInstaller, for example with
   [RunTI](https://github.com/aubymori/RunTI), and run `install.cmd`.
4. Press **Ctrl+Alt+Del**. If the security screen fails to appear, run
   `uninstall.cmd` before signing out.

## Recovery

If you cannot sign in, restore the snapshot. Without one, open a command prompt in
the Windows recovery environment and find your Windows drive letter. The example
reads the registry from `D:`. The paths stored in the values stay `C:\Windows`,
the letter Windows uses once it is running.

```cmd
reg load HKLM\OFF D:\Windows\System32\config\SOFTWARE
reg add "HKLM\OFF\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.LogonUX" /v DllPath /t REG_SZ /d C:\Windows\system32\Windows.UI.Logon.dll /f
reg add "HKLM\OFF\Microsoft\WindowsRuntime\ActivatableClassId\Windows.Internal.UI.Logon.Controller.LockScreenHost" /v DllPath /t REG_SZ /d C:\Windows\system32\logoncontroller.dll /f
reg unload HKLM\OFF
```

## Credits and license

Based on **AuthUX** by the World Windows Federation and its contributors, which
builds on the ConsoleLogon decompilation, and on **dui70** (a submodule).
Licensed under the GNU GPL version 3, see `LICENSE`.

Changed from AuthUX on 2026-11-29: Windows 98 colours, fonts and dialog layout in
`resources/authui*.xml`; plain teal background without branding; user list sized
to the dialog; button text; build workflow and scripts.
