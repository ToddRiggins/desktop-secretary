# Desktop Secretary TODO

Status key: `[ ]` open, `[x]` done, `[~]` in progress.

## High priority — data safety and lifecycle

- [x] Fix OLE drop contract: do not report `DROPEFFECT_MOVE` when the sink did not move files; remember `HasFiles`, honor the incoming effect mask, and set `CFSTR_PERFORMEDDROPEFFECT` for optimized moves. (`src/ui/drop_target.cpp`, `IDropSink::OnPathsDropped`)
- [x] Write `state.ini` atomically: temp file, checked writes, flush, replace; never truncate the live state in place. (`src/core/state.cpp`)
- [x] Protect tab contents on close: refuse to close a tab that still has items or files in its backing folder; provide a clear message. (`src/ui/group_window.cpp::CloseTab`)
- [x] Handle host shutdown: `WM_CLOSE`, `WM_QUERYENDSESSION`, `WM_ENDSESSION`; route through `Shutdown()`. Fix installer inability to close the tray app. (`src/app.cpp`, `installer/DesktopSecretary.iss`)
- [x] Add single-instance mutex and activate the existing instance instead of creating a second tray/state writer. (`src/main.cpp`, `AppMutex`)
- [x] Validate/recreate tab folders before drops; on move failure report an error and do not add a reference to the original path. (`src/ui/group_window.cpp`)
- [x] Remove the failed-drop fallback that creates loose Desktop references which disappear on the next load. (`src/ui/group_window.cpp::OnPathsDropped`)

## Medium priority

- [x] Fix left/top resize: use screen coordinates instead of client coordinates so the edge follows the pointer. (`src/ui/group_window.cpp::UpdateResize`)
- [x] Honor the tab under the drop point instead of always using the active tab.
- [x] Only let **Move to Desktop** move files inside the active tab folder; external references should be forgotten, not moved.
- [x] Preserve entries for offline/unavailable paths: prune only on `ERROR_FILE_NOT_FOUND`/`ERROR_PATH_NOT_FOUND`, not on network/USB errors.
- [x] Call `EnsureVisible()` from `Show()` and handle `WM_DISPLAYCHANGE` so groups can be recovered after monitor changes.
- [x] Move file operations and icon extraction off the UI/OLE thread; show progress or at least avoid a frozen window.
- [x] Run manual **Check for updates** on a worker thread with cancel/progress.
- [x] Position the update progress dialog on a visible monitor; the hidden tray host has a zero rect.
- [x] Restore the tray icon after Explorer restarts (`TaskbarCreated`) and retry a failed `NIM_ADD`.
- [x] Add tab overflow handling: scrolling/chevrons and keep the active tab addressable.
- [x] Fix Settings dialog DPI sizing (`AdjustWindowRectExForDpi`, `WM_DPICHANGED`).
- [x] Resolve the real Desktop with `SHGetKnownFolderPath(FOLDERID_Desktop)` for release builds; keep the literal profile path for isolated development tests.
- [x] Prevent tab header overflow from making active tabs invisible/unclickable.

## Low priority

- [x] Empty tab name + OK should show validation or close; currently a dead button.
- [x] Check `GlobalLock` and `SetClipboardData` in `CopyItemPath`.
- [x] Honor the `WM_DPICHANGED` suggested rectangle and re-anchor drag/resize state.
- [x] Reset/recompute the hover index after wheel scrolling.
- [x] Use disjoint group-menu ID ranges or a per-menu map; current ranges collide at 200+ open groups.
- [x] Make autostart failure visible and verify the stored command path.
- [x] Skip prerelease/draft releases or compare only the numeric release prefix.
- [x] Fail a download on read/query errors even when `Content-Length` is absent.
- [x] Route update-install exit through `Shutdown()` instead of `PostQuitMessage` directly.
- [x] Track Settings modality; do not blindly re-enable an owner that is still modal.
- [x] Fix `IEnumFORMATETC::Skip` return values.
- [x] Canonicalize duplicate-path checks; `SamePath` currently does ordinal-only comparison.
- [x] Validate `tab.folder` when loading roaming state; absolute `%LOCALAPPDATA%` paths can be stale on another machine.
- [x] Surface init/state-write failures instead of exiting silently.

## Optimizations

- [x] Cache D2D brushes, gradient resources, and text layouts per render-target generation.
- [x] Remove the full WIC-to-DIB copy in `Render()`; render directly into the DIB/WIC surface.
- [x] Load item icons lazily and reuse one shell image list.
- [x] Avoid full prune/state writes after every drop; batch and debounce saves.
- [x] Cache group card rects during a drag instead of calling `GetWindowRect` for every group on every mouse move.
- [x] Reserve state text/vectors and reuse download buffers.
- [x] Share D2D/DWrite/WIC factories across groups.
- [x] Move `FileDataObject` path vectors instead of copying them.
- [x] Delete dead `DesktopPaths()`/`NameLess()` code and consolidate duplicated `Environment()` helpers.

## Features

- [x] Undo/move journal for drops and “Move to Desktop,” with destination/reveal/undo.
- [x] Hide/reopen closed tabs and archive their tab folders.
- [x] Permanently delete hidden groups.
- [x] Recovery scan for orphaned `Groups\<guid>` folders.
- [ ] Search/filter, sort, and multi-select within tabs.
- [ ] File-system watcher per tab folder for external changes.
- [ ] Keyboard navigation and accessibility/UI Automation support.
- [ ] Tab overflow chevrons, drag-to-reorder, middle-click close.
- [ ] Group locking, roll-up, snap gap/guides, and layout snapshots/backups.
- [ ] Tray resilience: `TaskbarCreated`, `NIM_SETVERSION`, activation on second launch.
- [ ] Updater hardening: digest/signature verification, last-check caching, skip-version, background manual check, temp-installer cleanup.
- [ ] Diagnostics: logging, state backup/export, recovery dialog.
- [ ] Tests: state round-trip, closed-group lifecycle, move collision/failure, resize geometry, updater decisions.
- [ ] Show/reveal tab folder and import existing folders.
