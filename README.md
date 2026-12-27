# CScope

CScope is an ASI plugin for GTA San Andreas that lets you toggle the sniper scope with the right mouse button. Right-click once to aim and again to exit. You can also enable a second zoom level, exit the scope after each shot, or automatically return to your previous zoom level after reloading. The mouse wheel still works for fine adjustments.

## Requirements

- GTA San Andreas 1.0 US for Windows
- An ASI loader

## Installation

1. Download `CScope.asi` from the [latest release](https://github.com/nightaiga/CScope/releases/latest) and place it next to `gta_sa.exe`.
2. Disable any other mods that toggle sniper aiming.
3. Start the game and make sure aiming is bound to the right mouse button.

## CScope.ini

On first launch, CScope creates `CScope.ini` next to the plugin. It preserves any existing file. If the folder is read-only and the file is missing, CScope uses the defaults below.

Edit the `[CScope]` section and restart the game to apply changes. Use `1` to enable an option and `0` to disable it.

| Setting | Default | Description |
| --- | --- | --- |
| `Enabled` | `1` | Enables the plugin. |
| `ToggleAim` | `1` | Right-click to toggle the scope. Set to `0` for hold-to-aim. |
| `DoubleZoom` | `0` | The first click opens the scope, the second zooms in, and the third closes it. Requires `ToggleAim=1`. |
| `FirstFOV` | `70` | Field of view for the first zoom level, in degrees. Accepts integers from 16 to 70. |
| `SecondFOV` | `15` | Field of view for the second zoom level, in degrees. Use an integer of at least 15 and less than `FirstFOV`. |
| `ExitAfterShot` | `0` | Closes the scope after each shot. |
| `AutoRescope` | `0` | Closes the scope during reload and restores the previous zoom level when the next round is ready. |
