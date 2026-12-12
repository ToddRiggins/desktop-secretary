<p align="center">
  <img src="docs/banner.svg" alt="Desktop Secretary — tabbed desktop groups for Windows" width="100%">
</p>

<p align="center">
  <img alt="Windows 10/11" src="https://img.shields.io/badge/Windows-10%20%2F%2011-62cdfd?style=flat-square&logo=windows&logoColor=white">
  <img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-a78bfa?style=flat-square&logo=cplusplus&logoColor=white">
  <img alt="Direct2D + DirectWrite" src="https://img.shields.io/badge/Direct2D-DirectWrite-62cdfd?style=flat-square">
  <img alt="Version 0.6.29" src="https://img.shields.io/badge/version-0.6.29-46d39a?style=flat-square">
  <img alt="MIT License" src="https://img.shields.io/badge/license-MIT-f4c76b?style=flat-square">
</p>

<p align="center">
  <a href="https://toddriggins.github.io/desktop-secretary-releases/">
    <img alt="Download Desktop Secretary 0.6.29" src="https://img.shields.io/badge/Download-0.6.29-46d39a?style=for-the-badge">
  </a>
  <a href="https://github.com/ToddRiggins/desktop-secretary-releases">
    <img alt="Releases and update feed" src="https://img.shields.io/badge/Releases%20%26%20update%20feed-desktop--secretary--releases-62cdfd?style=for-the-badge">
  </a>
</p>

<p align="center">
  <a href="https://toddriggins.github.io/desktop-secretary-releases/"><strong>Download</strong></a> ·
  <a href="#install">Install</a> ·
  <a href="docs/manual.html"><strong>Manual</strong></a> ·
  <a href="#build-from-source"><strong>Build</strong></a> ·
  <a href="#how-items-move"><strong>How moves work</strong></a>
</p>

---

**Desktop Secretary** is a native Windows desktop organizer built from small,
translucent group windows with **tabs**. Each tab owns a real folder. Drop files
or folders onto a tab and they are **moved** into that folder — the Desktop icon
disappears and the group keeps them one click away.

No Electron. No Godot. No runtime. A single C++20 executable using Win32,
Direct2D, and DirectWrite.

<p align="center">
  <img src="docs/group-preview.png" alt="Desktop Secretary 0.6.29 group with Work, Games, and Archive tabs, header hide/roll-up buttons, real files, and the status bar" width="760">
</p>

Installers and the in-app update feed live in the public
[desktop-secretary-releases](https://github.com/ToddRiggins/desktop-secretary-releases)
repository.

## 🔗 Project links

| | |
|---|---|
| **Source code** | https://github.com/ToddRiggins/desktop-secretary |
| **Downloads** | https://toddriggins.github.io/desktop-secretary-releases/ |
| **Release repository and update feed** | https://github.com/ToddRiggins/desktop-secretary-releases |
| **Latest download** | https://toddriggins.github.io/desktop-secretary-releases/ |
| **Manual** | [docs/manual.html](docs/manual.html) |

## ✨ What it does

| | |
|---|---|
| 🗂️ **Tabbed groups** | Add, rename, close, drag-reorder, or middle-click-close tabs. Overflowing tabs get chevrons. |
| 🎛️ **Header controls** | Flat minus button hides the group; the button below it rolls the group up or expands it. |
| 🪟 **Group stacking** | Clicking or moving a group brings it above other groups while keeping it below normal apps. |
| 📋 **Tray group list** | The tray menu lists every group alphabetically in its active tab color. Click one to show or hide that group. |
| 🎨 **Tab colors** | Right-click a tab → **Tab color** and choose from 15 professional palette colors or open the custom color picker. Colored tabs use white labels with a black shadow. |
| 🧮 **Windows-style sorting** | Sort by Name, Date modified, Date created, Date accessed, Type, or Size, ascending or descending. Folders always stay before files, matching Windows Explorer. |
| 🪟 **Windows item menu** | Right-click any file or folder for the standard Windows shell menu, including Open, Open with, Copy as path, Send to, Cut/Copy, Delete, Properties, and installed application actions. |
| 🧹 **Remove group or tab** | Remove a tab or an entire group while moving its files to the Desktop first. Unlike Hide, Remove does not keep the tab/group in the app. |
| 📡 **Live folders** | Each tab watches its backing folder, so files added, renamed, or removed in Explorer appear or disappear automatically. |
| 🙈 **Hide and reopen** | Hiding a group keeps its tabs, folder, and files. Reopen it from the tray group list or the **Groups** submenu. |
| 📥 **Move-in, not link-in** | Dropping an item moves it into the active tab's folder under `%LOCALAPPDATA%`. |
| 📤 **Drag back out** | Drag any item to the Desktop or Explorer; Windows moves it there and the group prunes it. |
| 🖱️ **Resizable cards** | Drag any edge or corner. Drag the card or any tab to move the group; Ctrl+drag a tab to reorder it. Resizing snaps edges to other groups and screen edges with the same blue guide lines. Lock, roll up, and snap with configurable gaps. |
| 🪟 **Background groups** | Groups stay below normal app windows and do not take focus when clicked. Clicking or moving one raises it above other groups only. |
| 👀 **Peek / quick-hide** | `Ctrl+Alt+P` temporarily raises all groups above other apps. `Ctrl+Alt+H` hides or restores all groups; the tray menu also has **Show all groups** and **Quick-hide groups**. |
| 🖱️ **Outside-click selection** | Clicking outside a group clears its selected items and highlight. |
| 🔍 **Crisp text** | DirectWrite on a Direct2D surface at physical pixel size, per-monitor DPI aware. |
| 🌒 **Layered shell** | Rounded card with an inset canvas and an optional compact status bar showing drive free space, file/folder counts, recursive total size, and selection details. Folder totals are cached between launches; a recursive watcher updates tab and nested changes. |
| 🗂️ **Per-tab views** | Large, medium, or small icons, List, or Details. Right-click a tab or the card and choose View; Ctrl+mouse wheel changes icon size. |
| 🔄 **Built-in updates** | Automatic startup check (cached for 24 hours) plus manual **Check for updates…**. SHA-256 verification, Download/Cancel prompts, progress, and stale-installer cleanup. |
| 🧰 **Diagnostics** | App log, automatic `state.ini.bak`, state export, layout snapshots, and recovery prompts for unreadable state. |
| 📁 **Import folders** | Show a tab's folder in Explorer or import an existing folder as a tab without copying its files. |
| 🔒 **Private by design** | No telemetry, no account, no cloud, and no OneDrive redirection. |

## 📦 Install

1. **[Open the download page](https://toddriggins.github.io/desktop-secretary-releases/)** and download `DesktopSecretary-Setup-0.6.29.exe`.
2. Run it. The installer is per-user and needs no administrator rights.
3. Launch **Desktop Secretary** from the Start menu.

Release notes are linked from the [download page](https://toddriggins.github.io/desktop-secretary-releases/).

The installer places the app in `%LOCALAPPDATA%\Programs\Desktop Secretary`,
adds Start-menu and optional desktop shortcuts, and registers an uninstaller in
**Settings → Apps**.

Windows SmartScreen may show **Windows protected your PC** for this unsigned
build. Choose **More info → Run anyway**, or run `Unblock-File` on the downloaded
installer. See [Code signing and SmartScreen](#-code-signing-and-smartscreen).

## 🚀 Quick start

1. A group window appears with one empty tab. Right-click the tab and choose **New tab** to add more.
2. Drag files or folders from the Desktop onto that tab.
   They move into the tab's folder and leave the Desktop.
3. Double-click an item to open it.
4. Drag an item out to the Desktop or an Explorer window to move it back.
5. Drag an empty part of the card or any tab to move it; Ctrl+drag a tab to reorder tabs; drag an edge to resize it.
   Groups snap to other groups and screen edges with guide lines and a configurable gap; hold **Shift** to place freely.
6. Right-click a tab → **Tab color** to give each tab a distinct palette color.
7. Use the top-right **minus** button to hide the group, or the button below it to roll up/expand.
8. Right-click a group for sorting, view, folder import, lock, roll-up, and diagnostics actions.
9. Open the tray icon menu to see every group in its tab color; click one to show or hide it.
10. Press `Ctrl+Alt+P` to temporarily raise all groups above other windows; press again to send them back.
11. Press `Ctrl+Alt+H` to hide or restore every group.

## 🧭 How items move

```text
Desktop                              %LOCALAPPDATA%\Desktop Secretary\Groups
┌──────────────┐   drop on tab      ┌──────────────────────────────────────┐
│ report.docx  │ ─────────────────▶ │ {guid}\report.docx                   │
└──────────────┘   MoveFileEx       └──────────────────────────────────────┘
      icon disappears                         shown in the tab
```

- **Into a group:** the file is moved into the active tab's backing folder.
- **Out of a group:** the drop target (Desktop or Explorer) moves the file; the
  group removes the stale entry.
- **Between groups:** the destination moves the file into its folder; the source
  group prunes it.
- Files are never copied by the app, and group entries are not shortcuts.
  Removing a file from its group folder deletes it.
- New groups and tabs start empty. Legacy tabs that referenced loose Desktop
  files load empty; those files stay on the Desktop until you drag them in.

## ⚙️ Settings

Right-click the tray icon → **Settings…**

- **Font size:** Small / Normal / Large / Extra large.
- **Snap groups to edges:** align groups to other groups and screen edges while moving;
  hold **Shift** to bypass snapping.
- **Snap gap:** space in pixels between snapped groups, with guide lines while dragging.
- **Start Desktop Secretary with Windows:** per-user Run entry.

**Documentation** opens the built-in manual; **About Desktop Secretary** shows the version, license, creator, and clickable website, GitHub, and home links.

## 🗃️ Data locations

| Path | Contents |
|---|---|
| `%APPDATA%\Desktop Secretary\state.ini` | Group positions, sizes, tabs, tab colors, active tab, font scale, snap setting, hidden groups, lock/roll-up state |
| `%APPDATA%\Desktop Secretary\state.ini.bak` | Previous automatic state backup |
| `%APPDATA%\Desktop Secretary\app.log` | Diagnostics log |
| `%APPDATA%\Desktop Secretary\layout.snapshot.ini` | Explicit layout snapshot |
| `%LOCALAPPDATA%\Desktop Secretary\Groups\<guid>` | Files moved into tabs |
| `%LOCALAPPDATA%\Programs\Desktop Secretary` | Installed app and manual |

## 🧪 Development builds

A build running outside the installed folder — for example
`build\Release\DesktopSecretary.exe` — is detected as a **development build**.
It uses isolated data and never touches the installed app:

| Path | Contents |
|---|---|
| `%APPDATA%\Desktop Secretary Dev\state.ini` | Development group layout |
| `%LOCALAPPDATA%\Desktop Secretary Dev\Groups\<guid>` | Development tab folders |

The window/tray name is **Desktop Secretary Dev**, the Run entry is
`DesktopSecretaryDev`, and update checks are disabled so a dev run cannot
replace the installed app.

## 🔐 Code signing and SmartScreen

The setup executable is currently **unsigned**, so Windows SmartScreen can show
the blue **Windows protected your PC** dialog. That is a reputation warning, not
a malware detection.

- To run a download: **More info → Run anyway**, or run
  `Unblock-File -Path .\DesktopSecretary-Setup-0.6.29.exe`.
- To remove the unsigned warning for distribution, sign with a trusted
  code-signing certificate or a managed signing service:
  - **OV certificate** — shows your verified publisher; SmartScreen reputation
    builds over downloads.
  - **EV certificate** — also shows your publisher, but EV no longer bypasses
    SmartScreen; reputation still builds.
  - **Azure Artifact Signing** (formerly Trusted Signing) — managed signing with
    your validated publisher identity.
- A self-signed certificate only helps on machines where its root is manually
  trusted; it provides no public reputation and is not a distribution fix.

With a certificate installed in the certificate store:

```powershell
tools\sign-release.ps1 -Thumbprint <certificate-thumbprint>
```

The script signs the app executable, rebuilds the Inno Setup installer, signs
the setup executable, and verifies both signatures. Add `-Machine` if the
certificate is in `LocalMachine\My`.

## 🛠️ Build from source

Requirements: Windows 10/11 x64 and Visual Studio C++ tools (MSVC 19.4x+ with
the Windows SDK).

```bat
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
build\Release\DesktopSecretary.exe
```

For Visual Studio 2022 use the `Visual Studio 17 2022` generator. If `cmake` is
not on `PATH`, use the copy shipped with Visual Studio.

Build the installer with [Inno Setup 6](https://jrsoftware.org/isinfo.php):

```bat
ISCC.exe installer\DesktopSecretary.iss
```

Output: `dist\DesktopSecretary-Setup-0.6.29.exe`.

## 🧱 Repository layout

```text
src/main.cpp             entry point, OLE lifetime
src/app.*                tray, groups, settings, documentation, about
src/core/desktop.*       literal Desktop enumeration
src/core/state.*         versioned state file (groups, tabs, folders)
src/core/strings.*       path helpers
src/ui/group_window.*    layered Direct2D card, tabs, resize, scroll
src/ui/drop_target.*     OLE drop target (move in)
src/ui/drag_source.*     OLE drag source (move out)
src/ui/settings_dialog.* font scale and startup dialog
resources/               icon, manifest, version resource
docs/                    manual, banner
installer/               Inno Setup script
```

## 🧹 Uninstall

**Settings → Apps → Installed apps → Desktop Secretary → Uninstall**.

The uninstaller removes the program, shortcuts, and Run entry. It does **not**
delete your grouped files; they remain in
`%LOCALAPPDATA%\Desktop Secretary\Groups`. Move them back to the Desktop before
deleting that folder.

## 📄 License

MIT. See [LICENSE](LICENSE).
