# AuthUX 98

A Windows 98 SE styled logon screen for Windows 10: a teal desktop with a grey
**Welcome to Windows** dialog.

> **This replaces the Windows logon screen and is untested. A fault can lock you
> out. Use a virtual machine, take a snapshot first, and disable BitLocker.**

## What it is

AuthUX's sign-in logic with a new interface of plain Windows dialogs in place of
its DirectUI screen. It is not `msgina.dll`, which Windows 10 no longer loads.

## Install

1. Download `AuthUX98-VB-x64` from the latest successful run under **Actions**.
   It is built for Windows 10 2004 to 22H2, 64-bit.
2. Take a snapshot.
3. Open a command prompt as TrustedInstaller, for example with
   [RunTI](https://github.com/aubymori/RunTI), and run `install.cmd`.
4. Press **Ctrl+Alt+Del**. If the security screen fails to appear, run
   `uninstall.cmd` before signing out.

## Windows 98 dialogs

For password sign-in the screen can show Windows 98's own dialog, using your copy
of its `mprserv.dll`. No Windows 98 files are part of this repository.

1. Copy `C:\WINDOWS\SYSTEM\MPRSERV.DLL` from Windows 98 to
   `C:\Windows\System32\mprserv98.dll` on Windows 10. Do not use the name
   `mprserv.dll`.
2. Choose a dialog with the `DWORD` value `Win98Dialog` under
   `HKLM\SOFTWARE\AuthUX`:

   | Value | Dialog |
   |---|---|
   | `2` (default) | Welcome to Windows |
   | `13` | Enter Windows Password |
   | `1` | Enter Network Password, with Domain |

3. Import `win98-colors.reg` from a TrustedInstaller prompt for grey classic
   controls.

For **Ctrl+Alt+Del**, copy `C:\WINDOWS\SYSTEM\KERNEL32.DLL` from Windows 98 to
`C:\Windows\System32\kernel98.dll`. Never overwrite `kernel32.dll`.

The screen follows Windows 98's own sequence:

| Moment | Shown |
|---|---|
| Logon | Desktop colour and the 98 logon dialog. Type the user name and password; **Cancel** opens Shut Down Windows, if policy allows shutting down without logging on |
| Locked | The logon dialog straight away. A key or click asks again |
| Ctrl+Alt+Del while logged on | Close Program. **End Task** ends at once, a second Ctrl+Alt+Del restarts |
| Logging on and off | Desktop colour. Text appears only for update progress |
| Shutting down or restarting | The 98 "shutting down" picture |
| Errors | Message boxes |

Import `win98-logon-flow.reg` as administrator so that Windows asks for a user
name and password as 98 did. `undo-logon-flow.reg` reverses it. The last name
that signed in successfully is filled in next time.

Optional files, each from your own copy of Windows 98, placed in
`C:\Windows\System32` under these names:

| Windows 98 file | Name |
|---|---|
| `WINDOWS\SYSTEM\MPRSERV.DLL` | `mprserv98.dll` |
| `WINDOWS\SYSTEM\KERNEL32.DLL` | `kernel98.dll` |
| `WINDOWS\SYSTEM\SHELL32.DLL` | `shell98.dll` |
| `WINDOWS\LOGOW.SYS` (a bitmap) | `logow98.bmp` |

Without them the dialogs use the same layouts built in. A PIN is typed into the
box labelled Password. Changing a password and other Ctrl+Alt+Del choices of
Windows 10 are not on Close Program, use Settings or the Start menu.

## Theme and wallpaper

When nobody is signed in, such as after starting the computer, Windows has no
user's colours to show. `set-theme.ps1` gives the logon screen its own. Run it in
an administrator PowerShell, signed in as the user whose look you want:

```cmd
powershell -ExecutionPolicy Bypass -File set-theme.ps1
```

| Arguments | Result |
|---|---|
| none | Your current colours and wallpaper |
| `-Theme file.theme` | The colours and wallpaper listed in a theme file |
| `-Wallpaper photo.jpg -Style Fill` | Your own picture: `Center`, `Tile`, `Stretch`, `Fit` or `Fill` |
| `-BackgroundColor "58 110 165" -Wallpaper ""` | A plain colour |
| `-Reset` | Teal background again |

Only classic colours and the wallpaper are used, not visual styles, fonts or
sizes. A locked computer keeps the signed in user's colours, with the logon
screen's background. Run the script again after changing your theme.

## Animations

Window transitions are off on the logon screen. While nobody is signed in, so are
menu and list animations, shadows and font smoothing. A signed in user's own
settings are not changed, and a locked computer keeps them. Import
`win98-logon-flow.reg` to also skip the first sign-in animation and the lock
screen.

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
builds on the ConsoleLogon decompilation.
Licensed under the GNU GPL version 3, see `LICENSE`.

Changed from AuthUX on 2026-11-29: Windows 98 colours, fonts and dialog layout in
`resources/authui*.xml`; Windows 98 dialogs (`win98dialog.cpp`); plain teal background without branding; user list sized
to the dialog; button text; build workflow and scripts.
