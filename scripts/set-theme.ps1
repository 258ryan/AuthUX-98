<#
Sets the logon screen's colours and wallpaper. Run in an elevated 64-bit
PowerShell. With no arguments the current user's colours and wallpaper are used.

  set-theme.ps1
  set-theme.ps1 -Theme C:\Themes\mine.theme
  set-theme.ps1 -Wallpaper C:\Pictures\photo.jpg -Style Fill
  set-theme.ps1 -BackgroundColor "58 110 165" -Wallpaper ""
  set-theme.ps1 -Reset
#>
param(
	[string]$Theme,
	[string]$Wallpaper,
	[ValidateSet('Center', 'Tile', 'Stretch', 'Fit', 'Fill')]
	[string]$Style,
	[ValidatePattern('^\d{1,3} \d{1,3} \d{1,3}$')]
	[string]$BackgroundColor,
	[switch]$Reset
)

$ErrorActionPreference = 'Stop'

$admin = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $admin.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run this as administrator.' }
if (-not [Environment]::Is64BitProcess) { throw 'Run this in 64-bit PowerShell.' }

$own = 'HKEY_LOCAL_MACHINE\SOFTWARE\AuthUX'
$logonColors = 'HKEY_USERS\.DEFAULT\Control Panel\Colors'
$logonDesktop = 'HKEY_USERS\.DEFAULT\Control Panel\Desktop'

function Set-Value($key, $name, $value) { [Microsoft.Win32.Registry]::SetValue($key, $name, $value) }

if ($Reset) {
	Set-Value $own 'CustomTheme' 0
	Write-Host 'Custom theme off. The background is teal again.'
	return
}

$colors = @{}
$desktop = @{} # only what is to be changed

if ($Theme) {
	$file = (Resolve-Path -LiteralPath $Theme).ProviderPath
	$folder = (Split-Path -Parent $file) + '\'
	$section = ''
	foreach ($line in Get-Content -LiteralPath $file) {
		if ($line -match '^\s*\[(.+)\]\s*$') { $section = $Matches[1]; continue }
		if ($line -notmatch '^\s*([^;=]+?)\s*=\s*(.*?)\s*$') { continue }
		$name = $Matches[1]
		$value = $Matches[2]
		if ($section -eq 'Control Panel\Colors' -and $value -match '^\d+ \d+ \d+$') {
			$colors[$name] = $value
		} elseif ($section -eq 'Control Panel\Desktop' -and @('Wallpaper', 'WallpaperStyle', 'TileWallpaper') -contains $name) {
			if ($name -eq 'Wallpaper') {
				$value = [Environment]::ExpandEnvironmentVariables(($value -ireplace '%ThemeDir%', $folder.Replace('$', '$$')))
			}
			$desktop[$name] = $value
		}
	}
	if (-not $colors.Count) { Write-Warning 'This theme lists no colours, they are left as they are.' }
} elseif (-not ($PSBoundParameters.ContainsKey('Wallpaper') -or $BackgroundColor -or $Style)) {
	$source = Get-Item 'HKCU:\Control Panel\Colors'
	foreach ($name in $source.GetValueNames()) { $colors[$name] = [string]$source.GetValue($name) }
	$source = Get-Item 'HKCU:\Control Panel\Desktop'
	foreach ($name in 'Wallpaper', 'WallpaperStyle', 'TileWallpaper') { $desktop[$name] = [string]$source.GetValue($name) }
}

if ($PSBoundParameters.ContainsKey('Wallpaper')) {
	$desktop['Wallpaper'] = if ($Wallpaper) { (Resolve-Path -LiteralPath $Wallpaper).ProviderPath } else { '' }
}
if ($Style) {
	$desktop['WallpaperStyle'] = @{ Center = '0'; Tile = '0'; Stretch = '2'; Fit = '6'; Fill = '10' }[$Style]
	$desktop['TileWallpaper'] = if ($Style -eq 'Tile') { '1' } else { '0' }
}
if ($BackgroundColor) { $colors['Background'] = $BackgroundColor }

# The logon screen reads a bitmap from a folder only administrators can change
if ($desktop['Wallpaper']) {
	Add-Type -AssemblyName System.Drawing
	$image = [System.Drawing.Image]::FromFile($desktop['Wallpaper'])
	try { $copy = New-Object System.Drawing.Bitmap $image } finally { $image.Dispose() }
	$folder = Join-Path $env:SystemRoot 'AuthUX'
	New-Item -ItemType Directory -Force $folder | Out-Null
	$target = Join-Path $folder 'wallpaper.bmp'
	try { $copy.Save($target, [System.Drawing.Imaging.ImageFormat]::Bmp) } finally { $copy.Dispose() }
	$desktop['Wallpaper'] = $target
}

foreach ($name in $colors.Keys) { Set-Value $logonColors $name $colors[$name] }
foreach ($name in $desktop.Keys) { Set-Value $logonDesktop $name $desktop[$name] }
Set-Value $own 'CustomTheme' 1

Write-Host 'Logon screen theme set. It shows from the next time the logon screen starts.'
