CREATE TABLE IF NOT EXISTS presence (
  room_id TEXT NOT NULL REFERENCES rooms(id) ON DELETE CASCADE,
  client_id TEXT NOT NULL,
  name TEXT NOT NULL,
  x REAL,
  y REAL,
  seen_at INTEGER NOT NULL,
  PRIMARY KEY(room_id,client_id)
);
