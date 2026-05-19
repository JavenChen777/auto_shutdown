# Copilot Instructions
Always respond in Chinese (Simplified).

## Project Overview
This repository is a native Windows C++ application for automatic power actions.
Current features:
- User-configurable countdown timer
- Network traffic monitoring that triggers an action after traffic remains below a threshold for a configured duration
- Win32 desktop UI with system tray support

Design goal:
Keep the code easy to extend with additional triggers and actions.

## Tech Stack
- Language: C++17
- Build system: CMake
- UI: Win32 API and common controls
- Windows APIs:
  - IP Helper API for network statistics
  - Shell API for tray icon behavior
  - Win32 power/shutdown APIs for shutdown, reboot, and sleep

## Build And Run
Use CMake from the repository root.

Typical commands:
```powershell
cmake -S . -B build
cmake --build build --config Release
```

Executable output:
- `build/Release/AutoShutdown.exe` for multi-config generators
- `build/AutoShutdown.exe` for single-config generators

## Architecture
Keep responsibilities separated by area:
- `src/main.cpp`: application entry point and common control initialization
- `src/ui/`: Win32 window creation, control wiring, tray behavior, status updates
- `src/core/ShutdownScheduler.*`: countdown scheduling and action execution helpers
- `src/core/NetworkMonitor.*`: adapter enumeration and low-traffic detection
- `src/core/Settings.*`: registry-backed persistence for user settings

## Development Conventions
- Prefer small, focused classes over large utility files.
- Keep Windows-specific code in `src/ui/` or `src/core/` instead of spreading API calls everywhere.
- When adding a new trigger, model it after `NetworkMonitor` with explicit configuration, lifecycle, and callback boundaries.
- When adding a new system action, extend the action selection in `Settings`, `MainWindow`, and `ShutdownScheduler` together.
- Preserve Unicode-safe Win32 usage by preferring wide-character APIs.
- Avoid introducing framework dependencies unless they materially reduce complexity.

## Extension Points
Likely future additions:
- Idle-time trigger
- CPU or process-based trigger
- Schedule presets
- Delayed warning dialog before action execution
- Startup registration and background launch improvements

Implement new features by reusing the existing split:
- UI state and controls in `MainWindow`
- OS-facing logic in a dedicated core class
- persistence additions in `Settings`

## Pitfalls
- Sleep support requires `PowrProf` at link time.
- Shutdown and reboot can fail if Windows privilege elevation is restricted.
- Network adapter indexes can change across environments; always refresh adapters from the live system before assuming saved values remain valid.
- Avoid blocking the UI thread. Long-running or polling behavior belongs in worker threads like the existing monitor/scheduler classes.

## Testing Guidance
There are no automated tests yet.
Before merging changes, at minimum verify:
- Countdown start and cancel
- Traffic monitor enabling and disabling
- Action selection persistence
- Tray minimize/restore behavior

## Related Files
If more documentation is added later, link to it here instead of duplicating large explanations.
