-- Les livres et les livres audio du cloud (src/media.js) : leurs fichiers sont dans R2, « media/<id>/<n> ».
CREATE TABLE media (
    id INTEGER PRIMARY KEY AUTOINCREMENT, -- jamais repris : un fichier en retard ne va pas dans un autre livre
    kind TEXT NOT NULL,                   -- book, audio
    source TEXT NOT NULL,                 -- gutenberg, librivox ; upload : envoyé par une liseuse
    key TEXT NOT NULL,                    -- son identifiant dans la source ; upload : le nom du fichier
    title TEXT NOT NULL,
    author TEXT NOT NULL DEFAULT '',
    detail TEXT NOT NULL DEFAULT '',      -- la durée d'un livre audio
    folder TEXT NOT NULL DEFAULT '',      -- où le ranger sur la liseuse, vide : pas de dossier
    files TEXT NOT NULL,                  -- JSON : [{ name, url, size }]
    stored INTEGER NOT NULL DEFAULT 0,    -- combien sont dans R2 : les premiers de la liste
    bytes INTEGER NOT NULL DEFAULT 0,
    tries INTEGER NOT NULL DEFAULT 0,     -- les passages du cron sans un seul fichier de plus
    next_at INTEGER NOT NULL DEFAULT 0,   -- ms, pas avant pour le cron
    saved_at INTEGER,                     -- ms, quand le dernier fichier est arrivé ; NULL : pas complet
    UNIQUE (kind, source, key)
);
