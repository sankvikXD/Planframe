# Planframe Team v0.1.1 — Beta
Separate online Windows application for Planframe's team workspace.

**Reliability update:** independent local recovery copies per room/tab; legacy recovery migrated automatically; export recovery copies even when the room is unavailable; safer closing when a local backup cannot be saved; fewer idle presence writes; SQLite-backed integration tests for offline/stale merges and conflicting edits.

- Create a private shared room, copy an invitation link, and join with a name.
- Share blocks, shapes, connections, conditions and return links with other editors.
- Near-real-time synchronization, participant list and remote cursors.
- Three-way merge for independent edits; conflicting changes are preserved locally and must be resolved explicitly.
- Import or export .pln and export Markdown for AI.
- Owners can reset the invitation key and delete their room.
- One Windows x64 executable; requires Microsoft Edge WebView2 Runtime and an internet connection.
- No account is necessary for this beta. Anyone holding the current room invite can edit. Do not share links publicly. Export an important project as .pln for a local backup. Beta service availability and limits may change.

Team is independent of the offline Planframe app and does not replace or update it. Its online UI updates independently from its Windows wrapper.
