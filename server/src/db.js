// D1 : les identifiants entiers des séries et des chapitres (comme Suwayomi), rattachés à
// (source, clé du site). Pas de bibliothèque ni de progression : le Kobo les garde lui-même.
// Une liste entière part en un seul paramètre JSON (json_each) : une requête, pas une par ligne.

export function manga(row) {
    if (!row) return null;
    return { ...row, genre: JSON.parse(row.genre || '[]'), initialized: !!row.initialized };
}

// Les séries d'une liste du site : créées ou mises à jour. Rend les lignes, dans l'ordre de la liste.
export async function saveMangas(db, source, list) {
    if (!list.length) return [];
    const items = list.map((m) => ({ key: m.key, title: m.title || '', thumbnail: m.thumbnail || null, genre: JSON.stringify(m.genre || []) }));
    const { results } = await db
        .prepare(
            `INSERT INTO mangas (source, key, title, thumbnail, genre)
             SELECT ?1, json_extract(value, '$.key'), json_extract(value, '$.title'),
                    json_extract(value, '$.thumbnail'), json_extract(value, '$.genre')
             FROM json_each(?2) WHERE true
             ON CONFLICT (source, key) DO UPDATE SET
                title = excluded.title,
                thumbnail = COALESCE(excluded.thumbnail, thumbnail),
                genre = CASE WHEN initialized THEN genre ELSE excluded.genre END
             RETURNING *`,
        )
        .bind(source, JSON.stringify(items))
        .all();
    const byKey = new Map(results.map((r) => [r.key, manga(r)]));
    return list.map((m) => byKey.get(m.key)).filter(Boolean);
}

export async function getManga(db, id) {
    return manga(await db.prepare('SELECT * FROM mangas WHERE id = ?').bind(id).first());
}

export async function saveDetails(db, id, d) {
    const row = await db
        .prepare(
            `UPDATE mangas SET title = ?2, thumbnail = COALESCE(?3, thumbnail), description = ?4, genre = ?5, initialized = 1
             WHERE id = ?1 RETURNING *`,
        )
        .bind(id, d.title || '', d.thumbnail || null, d.description || '', JSON.stringify(d.genre || []))
        .first();
    return manga(row);
}

// Les chapitres du site (du premier au dernier) : source_order = leur rang à partir de 1.
// Ceux que le site n'a plus sont effacés. Rend tous les chapitres de la série.
export async function saveChapters(db, mangaId, list) {
    const items = JSON.stringify(list.map((c) => ({ key: c.key, name: c.name, number: c.number ?? -1 })));
    await db.batch([
        db
            .prepare(
                `DELETE FROM chapters WHERE manga_id = ?1
                 AND key NOT IN (SELECT json_extract(value, '$.key') FROM json_each(?2))`,
            )
            .bind(mangaId, items),
        db
            .prepare(
                `INSERT INTO chapters (manga_id, key, name, number, source_order)
                 SELECT ?1, json_extract(value, '$.key'), json_extract(value, '$.name'),
                        json_extract(value, '$.number'), key + 1
                 FROM json_each(?2) WHERE true
                 ON CONFLICT (manga_id, key) DO UPDATE SET
                    name = excluded.name, number = excluded.number, source_order = excluded.source_order`,
            )
            .bind(mangaId, items),
    ]);
    return getChapters(db, mangaId);
}

export async function getChapters(db, mangaId) {
    const { results } = await db
        .prepare(
            `SELECT c.*, k.saved_at, k.saved_at IS NULL AND k.removed = 0 AS cloud_waiting FROM chapters c LEFT JOIN cloud_chapters k ON k.chapter_id = c.id
             WHERE c.manga_id = ? ORDER BY c.source_order`,
        )
        .bind(mangaId)
        .all();
    return results;
}

export async function getChapter(db, id) {
    return db
        .prepare(
            `SELECT c.*, k.saved_at, k.pages AS saved_pages FROM chapters c LEFT JOIN cloud_chapters k ON k.chapter_id = c.id
             WHERE c.id = ?`,
        )
        .bind(id)
        .first();
}

export async function getChapterAt(db, mangaId, order) {
    return db.prepare('SELECT * FROM chapters WHERE manga_id = ? AND source_order = ?').bind(mangaId, order).first();
}

export async function savePages(db, chapterId, pages) {
    await db
        .prepare('UPDATE chapters SET pages = ?2, pages_at = ?3 WHERE id = ?1')
        .bind(chapterId, JSON.stringify(pages), Date.now())
        .run();
}

const FOLLOW_MS = 30 * 24 * 3600e3;

// La bibliothèque d'un Kobo : ces séries sont suivies. Il peut y en avoir plusieurs (pas de compte) : une série
// que plus aucun n'envoie depuis FOLLOW_MS n'est plus suivie. Rend les séries, avec leur nombre de chapitres.
export async function setFollowed(db, ids) {
    const list = JSON.stringify(ids), now = Date.now();
    await db.batch([
        db.prepare('UPDATE mangas SET followed = 1, followed_at = ?2 WHERE id IN (SELECT value FROM json_each(?1))').bind(list, now),
        db.prepare('UPDATE mangas SET followed = 0 WHERE followed AND followed_at < ?').bind(now - FOLLOW_MS),
    ]);
    const { results } = await db
        .prepare(
            `SELECT m.*, (SELECT COUNT(*) FROM chapters c WHERE c.manga_id = m.id) AS chapter_count
             FROM mangas m WHERE id IN (SELECT value FROM json_each(?1))`,
        )
        .bind(list)
        .all();
    return results.map(manga);
}

// Les séries suivies à revoir : les moins récemment revues d'abord.
export async function followedToCheck(db, limit) {
    const { results } = await db
        .prepare('SELECT * FROM mangas WHERE followed ORDER BY COALESCE(checked_at, 0) LIMIT ?')
        .bind(limit)
        .all();
    return results.map(manga);
}

export async function markChecked(db, id) {
    await db.prepare('UPDATE mangas SET checked_at = ?2 WHERE id = ?1').bind(id, Date.now()).run();
}

export async function saveHealth(db, source, ok, error) {
    await db
        .prepare(
            `INSERT INTO source_health (source, ok, error, checked_at) VALUES (?1, ?2, ?3, ?4)
             ON CONFLICT (source) DO UPDATE SET ok = excluded.ok, error = excluded.error, checked_at = excluded.checked_at`,
        )
        .bind(source, ok ? 1 : 0, error || null, Date.now())
        .run();
}

export async function getHealth(db) {
    const { results } = await db.prepare('SELECT * FROM source_health').all();
    return new Map(results.map((r) => [r.source, r]));
}
