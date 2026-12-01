# Desktop Secretary

A Windows desktop organizer, rebuilt from scratch as a native C++ application.

Status: **pre-alpha**. The Godot 4 / GDScript 2.0.x application was retired on
2026-12-01 and its releases were withdrawn. No installer is currently
published.

## Direction

Instead of one large application window, Desktop Secretary will be a set of
small, rounded, translucent **gadget** windows ("groups"). Each group shows
real files from `%USERPROFILE%\Desktop`: the group is a view, never a storage
location. The app does not move or copy a file unless you explicitly ask it to.

Deliberate constraints:

- Files keep their real Desktop path. Nothing is imported into a database.
- No OneDrive support: the Desktop path is read literally from
  `%USERPROFILE%\Desktop`, never through Known Folder redirection.
- No Electron, no Godot runtime, no scripting engine; Win32 + GDI+.
- No cloud, no account, no telemetry.

## Prototype

`prototype/gadget/` is a single-file Win32 + GDI+ proof of concept: a rounded,
layered group card with translucent item tiles, real Desktop icons, drag-in
from Explorer (reference only), right-click font scaling persisted to
`%APPDATA%\DesktopGadgetPrototype\settings.ini`.

Build (Visual Studio 2022 C++ tools, x64):

```bat
cd prototype\gadget
build.bat
gadget.exe
```

See `prototype/gadget/README.md` for behavior and known limits.

## License

MIT. See `LICENSE`.
