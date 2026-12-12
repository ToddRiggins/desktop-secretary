# Desktop Secretary — working rules

## Direction

- Native C++20 (Win32 + Direct2D/DirectWrite), x64 Windows 10/11. No Godot,
  Electron, Node.js, or scripting runtime.
- The Godot 2.0.x app is retired. Its code and history are not part of this
  repository. Do not restore, port, or reference it.
- The product surface is one or more small rounded "group" windows over the
  real Desktop, not a single main app window.

## Data rules

- Tabs own real folders under `%LOCALAPPDATA%\Desktop Secretary\Groups\<guid>`.
  Dropping a file on a tab moves it into that folder; the desktop icon disappears.
- Dragging an item out lets the drop target move the file. Prune stale references
  when paths disappear.
- Never copy files implicitly and never delete a file when an item is removed
  from a tab; removal only forgets the reference.
- Development builds use `%APPDATA%\Desktop Secretary Dev` and
  `%LOCALAPPDATA%\Desktop Secretary Dev`; never write the installed app's data
  from a dev run.
- Do not disable SmartScreen or install self-signed roots to silence warnings.
  Signing requires a real OV/EV code-signing certificate; use
  `tools\sign-release.ps1` when one is available.
- Read the Desktop path literally as `%USERPROFILE%\Desktop`.
- No OneDrive / Known Folder redirection support. Do not add it.
- No telemetry, network calls, or background services unless the task
  explicitly asks for an updater.

## Release and installation

- Never install or update the installed app yourself. Do not run the installer
  against `%LOCALAPPDATA%\Programs\Desktop Secretary`.
- When a new version is built and packaged, push the source and release
  artifacts to GitHub first.
- After the push, tell the user the version and download link so they can update
  their installed copy and verify it.
- Use only the development build, or an isolated copy, for testing UI changes.

## Build and verify

```bat
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
```

The executable is `build\Release\DesktopSecretary.exe`. Do not commit `build/`,
temporary captures, or `%APPDATA%` state. Verify UI changes by running the
executable and capturing the real window, then close the test instance.
