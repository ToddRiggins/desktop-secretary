# Desktop Secretary

A native Windows desktop organizer: small, rounded, translucent **group
windows** that hold references to files already on your Desktop.

Status: **pre-alpha 0.1.0**. The Godot 2.0.x application and its releases were
retired on 2026-12-01; this repository is the C++ rewrite.

## What it does

- Each group is a layered, rounded card that lists real files and folders.
  Items are references; the app never moves or copies a file on its own.
- Tabs run across the top of each group, replacing the title bar. Click a tab to
  switch; double-click or right-click a tab to rename or close it; **+** adds a
  tab. Only the active tab's items are shown.
- Drag files or folders from Explorer onto a group to add them to the active
  tab. The drop is a link, so Explorer keeps the source untouched.
- Double-click an item to open it. The right-click menu has Open, Copy path,
  Show in Explorer, Remove from group, Font size, New tab, New group, Close
  group, and Exit.
- One inset canvas holds all items. Groups scroll vertically with the mouse
  wheel and an Explorer-style scrollbar (drag the thumb or click the track).
- Text is rendered with DirectWrite on a Direct2D surface at physical pixel
  size, so it stays crisp at every DPI and font scale.
- Groups are ordinary windows, not always-on-top: other applications cover
  them normally.
- Group position, tabs, active tab, contents, and font size are saved to
  `%APPDATA%\Desktop Secretary\state.ini`.
- A tray icon offers New group, Show all groups, Font size, and Exit.
- Per-monitor DPI aware. No OneDrive / Known Folder redirection: the Desktop
  path is read literally as `%USERPROFILE%\Desktop`.

## Build

Windows 10/11 x64 with Visual Studio C++ tools (MSVC 19.4x or newer).

```bat
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
build\Release\DesktopSecretary.exe
```

With Visual Studio 2022, use the `Visual Studio 17 2022` generator. If `cmake`
is not on `PATH`, use the copy shipped with Visual Studio under
`Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin`.

## Layout

```text
src/main.cpp             entry point, OLE lifetime
src/app.*                app instance, tray, group lifecycle, state saving
src/core/desktop.*       literal Desktop enumeration
src/core/state.*         UTF-16 state file read/write
src/core/strings.*       path helpers
src/ui/group_window.*    layered group card: draw, hit test, menu, scroll
src/ui/drop_target.*     OLE drop target (references only, LINK effect)
resources/app.rc         icon, manifest, version info
resources/app.manifest   PerMonitorV2 DPI, long paths, common controls v6
```

## Limits

- Fixed card size; twelve visible items per tab, wheel scrolling for more.
- No tab reordering or dragging items between tabs yet.
- No installer, autostart, thumbnails, or per-group options yet.
- No OneDrive support by design.

## License

MIT. See `LICENSE`.
