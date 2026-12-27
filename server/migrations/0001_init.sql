-- Une série d'une source : son identifiant entier, comme dans Suwayomi.
CREATE TABLE mangas (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    source TEXT NOT NULL,
    key TEXT NOT NULL,
    title TEXT NOT NULL DEFAULT '',
    thumbnail TEXT,
    description TEXT,
    genre TEXT NOT NULL DEFAULT '[]',
    initialized INTEGER NOT NULL DEFAULT 0,
    UNIQUE (source, key)
);

-- Un chapitre : source_order compte à partir de 1 (le premier chapitre), comme sourceOrder.
-- pages : les adresses des images (JSON), gardées un moment (pages_at, en ms).
CREATE TABLE chapters (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    manga_id INTEGER NOT NULL REFERENCES mangas (id),
    key TEXT NOT NULL,
    name TEXT NOT NULL,
    number REAL NOT NULL DEFAULT -1,
    source_order INTEGER NOT NULL,
    pages TEXT,
    pages_at INTEGER,
    UNIQUE (manga_id, key)
);
CREATE INDEX chapters_by_order ON chapters (manga_id, source_order);
