CREATE TABLE IF NOT EXISTS rooms (
  id TEXT PRIMARY KEY NOT NULL,
  editor_hash TEXT NOT NULL,
  owner_hash TEXT NOT NULL,
  revision INTEGER NOT NULL DEFAULT 0,
  project TEXT NOT NULL,
  created_at INTEGER NOT NULL,
  updated_at INTEGER NOT NULL
);
