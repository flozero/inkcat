-- Les sauvegardes des liseuses (src/backups.js) : une archive zip en base64, coupée en morceaux
-- (une ligne de D1 fait au plus 2 Mo).
CREATE TABLE backups (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    device TEXT NOT NULL,     -- l'identifiant de la liseuse (au hasard, fixe)
    name TEXT NOT NULL,       -- son nom, pour la choisir dans la liste
    hash TEXT NOT NULL,       -- le SHA-256 de l'archive
    size INTEGER NOT NULL,    -- la taille de l'archive, en octets
    created_at INTEGER        -- ms ; NULL tant que tous les morceaux ne sont pas arrivés
);
CREATE INDEX backups_by_device ON backups (device, created_at);

CREATE TABLE backup_chunks (
    backup INTEGER NOT NULL REFERENCES backups (id) ON DELETE CASCADE,
    n INTEGER NOT NULL,       -- à partir de 0
    data TEXT NOT NULL,
    PRIMARY KEY (backup, n)
);
