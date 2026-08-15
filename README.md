# TrafficMonitor Power Monitor

TrafficMonitor Power Monitor is a standalone TrafficMonitor plugin for displaying power readings from LibreHardwareMonitor. It is a separate plugin and does not modify or extend the official Hardware Monitor plugin.

## Features

- Automatically selects common CPU and GPU power sensors on first run.
- Provides a complete LibreHardwareMonitor sensor tree.
- Supports adding and removing any available reading.
- Handles NVIDIA `GPU Power` and `GPU Board Power` readings that LibreHardwareMonitor 0.9.6 reports as load sensors.
- Displays unavailable readings as `--` instead of zero.
- Stores selections in `PowerMonitor.ini` under the TrafficMonitor plugin configuration directory.
- Builds for x86 and x64 TrafficMonitor.

Automatic selection priorities:

| Hardware | Preferred readings |
| --- | --- |
| Intel CPU | `CPU Package` |
| AMD CPU | `Package` |
| NVIDIA GPU | `GPU Board Power`, `GPU Package`, `GPU Power` |
| AMD GPU | `GPU Package`, `GPU PPT` |
| Intel GPU | `GPU Total`, `GPU Package`, `GPU Power` |

LibreHardwareMonitor does not currently expose a generic whole-motherboard power reading. Supported PSU or external power-monitor readings remain available in the full sensor tree.

## Installation

1. Download the archive matching the TrafficMonitor architecture.
2. Extract the archive into the TrafficMonitor directory.
3. Run `PawnIO_setup.exe` as an administrator if PawnIO 2.2.0 is not already installed.
4. Restart TrafficMonitor.
5. Open `Options` > `General Settings` > `Advanced` > `Plugin Management`.
6. Select `Power Monitor`, open its options, and double-click readings to add or remove them.
7. Restart TrafficMonitor after changing the selected readings.

TrafficMonitor enumerates plugin items only during startup. The sensor tree saves changes immediately, but a restart is required before newly added items appear or removed items disappear from TrafficMonitor's display settings.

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
./scripts/Package.ps1 -Platform x64 -Version 1.0.0
```

Use `Win32` for the x86 build.

Dependencies are downloaded from pinned upstream artifacts and verified with SHA-256. Third-party DLLs are not committed to this repository.

## Security

LibreHardwareMonitor 0.9.6 uses PawnIO instead of the vulnerable WinRing0 driver. Installing PawnIO is an explicit administrative action; the plugin never installs a driver automatically.

## License

The plugin source is licensed under the MIT License. `include/PluginInterface.h` is an ABI-compatible declaration based on TrafficMonitor's plugin interface and remains subject to the TrafficMonitor upstream license. Redistributed LibreHardwareMonitor files remain under MPL 2.0 and their respective third-party licenses.
