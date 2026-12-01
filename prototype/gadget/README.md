# Rounded group gadget prototype

A single-file Win32 + GDI+ proof of concept for the next Desktop Secretary:
one small, rounded, translucent group window instead of a main app window.

## Run

Double-click `gadget.exe`, or:

```bat
build.bat
gadget.exe
```

## What it proves

- Rounded, layered card with a translucent dark surface, a translucent tile
  behind every file item, and a baked shadow.
- Real icons read from `%USERPROFILE%\Desktop`; files are **references only**.
- Drag files from Explorer onto the card: they are added to the group, not
  moved or copied. The drop target returns LINK, so Explorer keeps the source.
- Drag the empty card area to move the gadget.
- Double-click an item to open it; right-click for Open, Copy path, Remove, Exit.
- No taskbar button (`WS_EX_TOOLWINDOW`), topmost while the prototype runs.
- Right-click → **Font size** switches Small / Normal / Large / Extra large.
  The choice is saved in `%APPDATA%\DesktopGadgetPrototype\settings.ini`.
- No OneDrive support by design: the Desktop path is taken literally from
  `%USERPROFILE%\Desktop`, never through Known Folder redirection.

## Not in the prototype

- Persistence, multiple groups, settings, tray icon, startup, updater.
- Shell change notifications, thumbnails, per-monitor DPI scaling, acrylic.
- Real Explorer desktop-icon hiding; the card floats above the desktop.
