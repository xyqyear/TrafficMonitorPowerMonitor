# TrafficMonitor Power Monitor

TrafficMonitor Power Monitor is a standalone TrafficMonitor plugin for displaying power readings from LibreHardwareMonitor. It is a separate plugin and does not modify or extend the official Hardware Monitor plugin.

## Features

- Automatically selects common CPU and GPU power sensors on first run.
- Shows selected readings in an expanded summary at the top of the options tree.
- Jumps from a selected reading to its location in the complete sensor tree.
- Provides a complete LibreHardwareMonitor sensor tree.
- Supports adding and removing any available reading.
- Supports custom aliases and unit suffixes for every selected reading.
- Restores default appearance per reading or for all selected readings.
- Handles NVIDIA `GPU Power` and `GPU Board Power` readings that LibreHardwareMonitor 0.9.6 reports as load sensors.
- Displays unavailable readings as `--` instead of zero.
- Stores selections in `PowerMonitor.ini` under the TrafficMonitor plugin configuration directory.
- Builds for x86 and x64 TrafficMonitor.

Automatic selection priorities:

| Hardware | Preferred readings |
| --- | --- |
| Intel CPU | `CPU Package` |
| AMD CPU | `Package` |
| NVIDIA GPU | `GPU Package`, `GPU Power`, `GPU Board Power` |
| AMD GPU | `GPU Package`, `GPU PPT` |
| Intel GPU | `GPU Total`, `GPU Package`, `GPU Power` |

Common package-power readings use `CPU:` or `GPU:` as their default display label and `W` as their default unit. Other readings use the LibreHardwareMonitor sensor name followed by `:` and the standard unit for their sensor type.

LibreHardwareMonitor does not currently expose a generic whole-motherboard power reading. Supported PSU or external power-monitor readings remain available in the full sensor tree.

## Installation

1. Download the archive matching the TrafficMonitor architecture.
2. Extract the archive into the TrafficMonitor directory.
3. Run `PawnIO_setup.exe` as an administrator if PawnIO 2.2.0 is not already installed.
4. Restart TrafficMonitor.
5. Open `Options` > `General Settings` > `Advanced` > `Plugin Management`.
6. Select `Power Monitor` and open its options.
7. Use the expanded `Selected readings` branch to review enabled readings immediately.
8. Select a reading to edit its alias or unit, restore its defaults, or right-click it to locate it in the complete sensor tree.
9. Expand `All sensors` and double-click a sensor to add or remove it.
10. Restart TrafficMonitor after changing the plugin settings.

TrafficMonitor enumerates plugin items and display labels during startup. The plugin saves changes immediately, but a restart is required before they are reflected throughout TrafficMonitor. A custom unit changes the displayed suffix; it does not convert the numeric sensor value. Leaving an alias or unit blank restores its default value.

The resulting directory layout is:

```text
TrafficMonitor/
  TrafficMonitor.exe
  LibreHardwareMonitorLib.dll
  PawnIO_setup.exe
  ...LibreHardwareMonitor runtime dependencies...
  plugins/
    PowerMonitor.dll
```

Do not place `LibreHardwareMonitorLib.dll` or its dependencies in the `plugins` directory. TrafficMonitor attempts to load every DLL in that directory as a plugin.

## Build

Requirements:

- Visual Studio 2022 with Desktop development with C++
- C++/CLI support for MSVC v143
- .NET Framework 4.7.2 targeting pack
- Windows 10 or later SDK

```powershell
./scripts/Restore-Dependencies.ps1
msbuild TrafficMonitorPowerMonitor.sln -p:Configuration=Release -p:Platform=x64
./scripts/Package.ps1 -Platform x64 -Version 1.1.2
```

Use `Win32` for the x86 build.

Dependencies are downloaded from pinned upstream artifacts and verified with SHA-256. Third-party DLLs are not committed to this repository.

## Security

LibreHardwareMonitor 0.9.6 uses PawnIO instead of the vulnerable WinRing0 driver. Installing PawnIO is an explicit administrative action; the plugin never installs a driver automatically.

## License

The plugin source is licensed under the MIT License. `include/PluginInterface.h` is an ABI-compatible declaration based on TrafficMonitor's plugin interface and remains subject to the TrafficMonitor upstream license. Redistributed LibreHardwareMonitor files remain under MPL 2.0 and their respective third-party licenses.
