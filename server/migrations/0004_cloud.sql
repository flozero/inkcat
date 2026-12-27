-- Le cloud (src/cloud.js) : les chapitres gardés dans R2, pour tous les Kobo de ce serveur.
-- Un chapitre est lu dans R2 quand saved_at est là (toutes ses pages y sont), sinon il se remplit encore.
CREATE TABLE cloud_chapters (
    chapter_id INTEGER PRIMARY KEY,
    manga_id INTEGER NOT NULL,
    pages INTEGER NOT NULL DEFAULT 0,      -- combien il en a, 0 : pas encore commencé (le cron le prendra)
    stored INTEGER NOT NULL DEFAULT 0,     -- combien sont dans R2
    bytes INTEGER NOT NULL DEFAULT 0,
    saved_at INTEGER,                      -- ms, quand la dernière page est arrivée ; NULL : pas complet
    removed INTEGER NOT NULL DEFAULT 0,    -- 1 : retiré du cloud ; il n'y revient que si un Kobo le télécharge encore
    tries INTEGER NOT NULL DEFAULT 0,      -- les passages du cron sans une seule page de plus
    touched_at INTEGER NOT NULL DEFAULT 0  -- ms, la dernière page arrivée ou le dernier passage du cron
);
CREATE INDEX cloud_chapters_by_manga ON cloud_chapters (manga_id);

-- Les pages dans R2 (« pages/<chapitre>/<n> ») des chapitres au-dessus.
CREATE TABLE cloud_pages (
    chapter_id INTEGER NOT NULL,
    n INTEGER NOT NULL,
    bytes INTEGER NOT NULL,
    PRIMARY KEY (chapter_id, n)
) WITHOUT ROWID;

-- Les couvertures dans R2 (« covers/<série> »).
CREATE TABLE cloud_covers (
    manga_id INTEGER PRIMARY KEY,
    bytes INTEGER NOT NULL
);

-- Deux Kobo, un serveur : une série est suivie tant qu'un des deux l'a (followed_at, en ms : la dernière fois).
ALTER TABLE mangas ADD COLUMN followed_at INTEGER;
UPDATE mangas SET followed_at = unixepoch() * 1000 WHERE followed;
CREATE INDEX mangas_followed ON mangas (followed_at) WHERE followed;
