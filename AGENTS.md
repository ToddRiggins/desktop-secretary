# Desktop Secretary — working rules

## Direction

- Native C++20 (Win32 + Direct2D/DirectWrite), x64 Windows 10/11. No Godot,
  Electron, Node.js, or scripting runtime.
- The Godot 2.0.x app is retired. Its code and history are not part of this
  repository. Do not restore, port, or reference it.
- The product surface is one or more small rounded "group" windows over the
  real Desktop, not a single main app window.

## Data rules

- A group is a view of files that already exist. Never move, copy, rename, or
  delete a file as a side effect of showing or rearranging a group.
- Read the Desktop path literally as `%USERPROFILE%\Desktop`.
- No OneDrive / Known Folder redirection support. Do not add it.
- No telemetry, network calls, or background services unless the task
  explicitly asks for an updater.

## Build and verify

```bat
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
```

The executable is `build\Release\DesktopSecretary.exe`. Do not commit `build/`,
temporary captures, or `%APPDATA%` state. Verify UI changes by running the
executable and capturing the real window, then close the test instance.
