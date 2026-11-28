# TrayNest

TrayNest sends Windows application windows to the notification area so they can keep running in the background.

[Download for Windows x64](https://github.com/FelixChacolate/TrayNest/releases/latest)

## Getting started

1. On Windows 10 or 11 x64, extract the release ZIP and run **TrayNest.exe**.
2. In **Quick setup**, select **Enable** next to a running app. Minimizing or closing its window sends it to the tray when the corresponding rule is enabled.
3. Click the app's tray icon to restore its window. If the icon is hidden, expand the notification area's overflow menu. The main TrayNest tray menu also offers **Restore all hidden windows**.
4. Open **App rules** to change matching criteria and window behavior. Hold **Shift** while clicking a window's close button to bypass interception.

To create a rule for an app that is not running, select **App rules → Add manually** and enter a process name such as `notepad.exe`. You can also select **Pick window** to identify a running window or **Import file** to choose an executable.

Minimizing the TrayNest settings window sends it to the tray. Click the main TrayNest icon to reopen it.

## Settings and language

Settings are stored in `%APPDATA%\TrayNest` by default. Place an empty `portable.flag` beside the executable to keep settings and recovery state in that directory.

The **Language** menu in the lower-left corner offers Simplified Chinese, Traditional Chinese, English, Japanese, Korean, French, German, Spanish, Portuguese, and Russian. TrayNest follows the Windows display language by default and uses English when that language is unavailable.

## Shortcuts

| Input | Behavior |
| --- | --- |
| `Ctrl+Alt+Z` | Hide or restore managed windows. You can record a different shortcut in settings. |
| `Ctrl+Alt+M` | Send the active window to the tray when it matches an enabled rule. |
| `Shift` + click Close | Close the window without sending it to the tray. |
| Click the main tray icon | Open Settings or Quick Restore, depending on the `masterLeftClickAction` setting. |

## Command-line options

| Option | Behavior |
| --- | --- |
| `--silent` | Start in the background. |
| `--status` | Print JSON status. |
| `--toggle <exe>` | Toggle the visibility of a matching application window. |
| `--restore-all` | Restore all hidden managed windows. |
| `--exit` | Restore managed windows and exit. |
| `--settings` | Open Settings. |
| `--quick` | Open Quick Restore. |
| `--import <file>` | Import a rule from an executable or a compatible AutoHotkey file. |

## Importing AutoHotkey presets

Choose **App rules → Import file** and select an AutoHotkey file containing a single fixed executable path, such as `APP_EXE := "C:\Tools\Example.exe"`. TrayNest reads the path from the file without running the script. For scripts that construct a path at runtime or manage several programs, choose the executable directly.

The repository includes a [synthetic REAPER preset](tests/fixtures/reaper-preset.ahk) used by the import tests. After migration, turn off the original script's startup entry to avoid having both tools manage the same window.

## Building

From an x64 Visual Studio developer PowerShell with MSVC, the Windows SDK, CMake 3.20 or later, and Ninja:

```powershell
$env:VSLANG = '1033'
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
.\build\TrayNestTests.exe
```

The release executable is `build\TrayNest.exe`. It uses the static MSVC runtime and Windows system libraries. Run `dumpbin /dependents build\TrayNest.exe` from the same developer shell to inspect its dependencies.

## Troubleshooting

- If an icon is missing, check the notification area's overflow menu. TrayNest recreates its icons after Explorer restarts.
- If the configuration fails to load, TrayNest checks `config.json.bak`.
