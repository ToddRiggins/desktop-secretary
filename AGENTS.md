# Desktop Secretary — working rules

## Direction

- Native C++ (Win32 + GDI+), x64 Windows 10/11. No Godot, Electron, Node.js,
  or scripting runtime.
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

## Code

- C++20, MSVC. Keep the build usable with `prototype\gadget\build.bat` until a
  solution/CMake build replaces it.
- Prefer Win32 and GDI+ APIs already in use. Do not introduce new frameworks
  without the task asking for them.
- Verify UI changes on the real surface (launch the executable, capture the
  window), not by reasoning alone.
