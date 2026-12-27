-- Les séries suivies (la bibliothèque du Kobo, envoyée par syncLibrary) : le cron revoit leurs chapitres.
ALTER TABLE mangas ADD COLUMN followed INTEGER NOT NULL DEFAULT 0;
ALTER TABLE mangas ADD COLUMN checked_at INTEGER; -- ms, la dernière fois que le cron a revu les chapitres

-- La santé d'une source : le dernier test du cron (liste, série, chapitres, pages, une image).
CREATE TABLE source_health (
    source TEXT PRIMARY KEY,
    ok INTEGER NOT NULL,
    error TEXT,          -- l'étape et le message, si ça a raté (« chapters: 403 »)
    checked_at INTEGER NOT NULL
);
