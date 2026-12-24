# Planframe

A lightweight visual planning workspace: organize a project on an infinite canvas, connect its milestones, and hand the resulting plan to an AI assistant.

[Download the Windows executable](https://github.com/sankvikXD/Planframe/releases/latest) · [Open the browser version](https://sankvikxd.github.io/Planframe/) · [Planframe Team (Beta)](https://sankvikxd.github.io/Planframe/team/)

## Features

- Infinite canvas, smooth zoom, minimap and fit-to-view.
- Editable blocks, notes, statuses, colors and four block shapes: rounded, rectangle, oval, diamond.
- Dependency, conditional and return links; record whether a condition is met, not met or not evaluated.
- AND/OR input policies distinguish required parallel paths from alternative branches.
- Multi-select, group movement, copy/paste and undo/redo.
- Local autosave. Open or export editable `.pln` files.
- Export structured Markdown for AI: conditional transitions, recorded path availability, alternative merges, and return loops without dependency deadlocks.
- English interface, no account, no server, no telemetry.

## Windows

Download `Planframe.exe` from Releases. It's a single x64 Win32 executable with the interface embedded inside it. No installer, Electron, bundled Chromium, or .NET runtime. Requires Windows 10/11 x64 and the [Microsoft Edge WebView2 Evergreen Runtime](https://developer.microsoft.com/microsoft-edge/webview2/), typically already installed on Windows 11. The executable is currently unsigned; verify its SHA-256 using the accompanying checksum file.

The app works offline. On startup it checks the official GitHub releases for updates. Updates can be downloaded manually from the Updates menu or staged automatically (opt-in Auto-update on exit). Downloads are verified by SHA-256 and executable version; replacing the EXE happens after saving and closing the application. No updater service or admin privileges. The EXE remains unsigned. Workspace data is stored locally in the user's Windows profile. The desktop and browser workspaces are separate; use .pln to move a project between them. The file format is versioned JSON, not a proprietary binary format.

## Controls

| Key / action | Function |
| --- | --- |
| V | Move |
| Hold Shift or M + drag | Temporarily select blocks |
| Hold Space + drag | Temporarily pan |
| B | Add a block |
| L | Link two blocks |
| Ctrl+C / Ctrl+V | Copy / paste selection |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| Ctrl+A | Select all |
| Delete | Delete selected objects |
| Mouse wheel | Zoom |

## Build

On Windows, install Visual Studio C++ Build Tools, NuGet CLI, and Node.js. Then run:

```powershell
node tests/planframe.test.cjs
powershell -ExecutionPolicy Bypass -File desktop/build.ps1 -SmokeTest
```

The build produces `build/Planframe.exe` and `build/SHA256SUMS.txt`. The app uses Microsoft's WebView2 SDK with a statically linked loader. The browser UI is in `docs/` and can be served by any static HTTPS server.


## Planframe Team (Beta)

Team is a separate online workspace and Windows application. [Open Team](https://sankvikxd.github.io/Planframe/team/) or download the Team EXE from the dedicated **Team prerelease**. The offline version remains independent and stores its projects on the device.

Create a room, share the invitation privately, and edit together. The beta synchronizes changes and participant cursors approximately every 1.5 seconds, merges independent edits and flags competing changes instead of silently overwriting. Rooms require a secret invite key; anyone who has the key can edit. Owners can reset the invitation or delete the room. Team stores shared projects on its server, with independent local recovery copies for each room/tab on your device. Export important work as .pln. The beta is limited to 250 rooms, 32 active presence entries per room, and 620 KB per shared project. It is not intended for confidential enterprise data or guaranteed long-term hosting.

The frontend is in `docs/team/`, the backend and D1 schema are in `team/server/`, and the separately built native application is in `team/desktop/`. Run `node team/tests/team.test.cjs` to test merge and validation.
