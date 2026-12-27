// Le cloud : les chapitres qu'on a choisi d'y garder, dans R2, partagés entre tous les Kobo (pas de compte).
// Un Kobo les demande (want) ; le cron (cron.js, fillCloud) prend leurs pages sur le site. Une page qu'un Kobo lit
// pendant ce temps y est rangée au passage (index.js). Quand toutes y sont, le chapitre est « saved » : il se lit
// d'ici, même si le site est en panne ou ne l'a plus. Lire ou télécharger un chapitre ne l'y met pas.
//   R2 : pages/<chapitre>/<n>, covers/<série>. D1 : ce qui est gardé et sa taille (migrations/0004_cloud.sql).
// Une page est d'abord dans R2, puis comptée dans D1 : un chapitre « saved » a donc toutes ses pages.

// Le gratuit de R2 s'arrête à 10 Go, pour tout le compte : au-delà de MAX_BYTES, plus aucun chapitre n'est commencé (ceux qui le
// sont se finissent, dans ce qui reste).
export const MAX_BYTES = 8e9;
const MAX_CHAPTER = 300e6; // un chapitre plus gros n'est pas gardé
const DELETE_MAX = 1000;   // clés par appel, la limite de R2
const CLEAN_MAX = 100;     // chapitres effacés par appel, le cron fait la suite
const MAX_TRIES = 8;       // passages du cron sans une page de plus, de plus en plus espacés (~6 jours en tout)
const QUIET = 4 * 60e3;    // un chapitre qui a reçu une page il y a moins longtemps : un Kobo le télécharge

const pageKey = (chapterId, n) => `pages/${chapterId}/${n}`;
const coverKey = (mangaId) => `covers/${mangaId}`;

async function read(env, key) {
    const object = await env.CLOUD?.get(key);
    if (!object) return null;
    return new Response(object.body, {
        headers: { 'Content-Type': object.httpMetadata.contentType, 'Content-Length': String(object.size) },
    });
}

// Une page ou une couverture gardée : la réponse à envoyer, null si elle n'y est pas.
export const readPage = (env, chapterId, n) => read(env, pageKey(chapterId, n));
export const readCover = (env, mangaId) => read(env, coverKey(mangaId));

function put(env, key, image) {
    return env.CLOUD.put(key, image.bytes, { httpMetadata: { contentType: image.type } });
}

function getRow(env, chapterId) {
    return env.DB.prepare('SELECT * FROM cloud_chapters WHERE chapter_id = ?').bind(chapterId).first();
}

// Tout ce qui est gardé : les mangas, et les livres (media.js).
export async function usedBytes(env) {
    return env.DB.prepare(
        `SELECT (SELECT COALESCE(SUM(bytes), 0) FROM cloud_chapters) + (SELECT COALESCE(SUM(bytes), 0) FROM cloud_covers)
            + (SELECT COALESCE(SUM(bytes), 0) FROM media) AS used`,
    ).first('used');
}

// Les numéros des pages déjà gardées d'un chapitre.
export async function storedPages(env, chapterId) {
    const { results } = await env.DB.prepare('SELECT n FROM cloud_pages WHERE chapter_id = ?').bind(chapterId).all();
    return new Set(results.map((r) => r.n));
}

// ---------------------------------------------------------------------------
// Garder
// ---------------------------------------------------------------------------

// Une page de ce chapitre de count pages est-elle à garder ? Oui s'il est demandé (want), et s'il reste de la place
// quand il commence.
async function admit(env, chapter, count) {
    const row = await getRow(env, chapter.id);
    if (!row || row.removed) return false;
    if (row.saved_at) return row.pages === count;
    if (row.pages === count) return row.bytes < MAX_CHAPTER;
    if (row.pages) { // le site a changé ses pages : à refaire
        await remove(env, 'chapter_id = ?', chapter.id);
        await want(env, [chapter.id]);
    }
    if ((await usedBytes(env)) >= MAX_BYTES) return false;
    await env.DB.prepare('UPDATE cloud_chapters SET pages = ?2, tries = 0 WHERE chapter_id = ?1 AND NOT removed')
        .bind(chapter.id, count)
        .run();
    return true;
}

// Garde des pages ([{ n, image }]) d'un chapitre de count pages. touched : quand un Kobo l'a lu (0 : c'est le cron).
// Rend true si le chapitre est maintenant complet.
export async function storePages(env, chapter, count, pages, touched) {
    const whole = pages.filter((p) => p.image.whole);
    if (!env.CLOUD || !whole.length || !(await admit(env, chapter, count))) return false;
    for (const p of whole) await put(env, pageKey(chapter.id, p.n), p.image);
    const sizes = JSON.stringify(whole.map((p) => ({ n: p.n, bytes: p.image.bytes.length })));
    const [counted, , finished] = await env.DB.batch([
        env.DB.prepare(
            `INSERT INTO cloud_pages (chapter_id, n, bytes)
             SELECT ?1, json_extract(value, '$.n'), json_extract(value, '$.bytes') FROM json_each(?2)
             WHERE EXISTS (SELECT 1 FROM cloud_chapters WHERE chapter_id = ?1 AND NOT removed)
             ON CONFLICT (chapter_id, n) DO UPDATE SET bytes = excluded.bytes`,
        ).bind(chapter.id, sizes),
        env.DB.prepare(
            `UPDATE cloud_chapters SET tries = 0, touched_at = ?2,
                (stored, bytes) = (SELECT COUNT(*), SUM(bytes) FROM cloud_pages WHERE chapter_id = ?1)
             WHERE chapter_id = ?1 AND NOT removed`,
        ).bind(chapter.id, touched),
        env.DB.prepare(
            `UPDATE cloud_chapters SET saved_at = ?2
             WHERE chapter_id = ?1 AND NOT removed AND saved_at IS NULL AND stored = pages`,
        ).bind(chapter.id, Date.now()),
    ]);
    if (!counted.meta.changes) await env.CLOUD.delete(whole.map((p) => pageKey(chapter.id, p.n))); // retiré pendant ce temps
    return finished.meta.changes > 0;
}

export async function hasCover(env, mangaId) {
    return !!(await env.DB.prepare('SELECT 1 FROM cloud_covers WHERE manga_id = ?').bind(mangaId).first());
}

export async function storeCover(env, mangaId, image) {
    if (!env.CLOUD || !image.whole) return;
    await put(env, coverKey(mangaId), image);
    await env.DB.prepare(
        'INSERT INTO cloud_covers (manga_id, bytes) VALUES (?1, ?2) ON CONFLICT (manga_id) DO UPDATE SET bytes = excluded.bytes',
    )
        .bind(mangaId, image.bytes.length)
        .run();
}

// ---------------------------------------------------------------------------
// Ce que le cron prend
// ---------------------------------------------------------------------------

// Les chapitres à garder (leurs identifiants) : ceux déjà gardés ou en attente ne changent pas.
export async function want(env, ids) {
    const list = JSON.stringify(ids);
    await clean(env, 'chapter_id IN (SELECT value FROM json_each(?))', list); // un reste d'avant, pas encore effacé
    await env.DB.prepare(
        `INSERT INTO cloud_chapters (chapter_id, manga_id)
         SELECT id, manga_id FROM chapters WHERE id IN (SELECT value FROM json_each(?))
         ON CONFLICT (chapter_id) DO UPDATE SET removed = 0, tries = 0, touched_at = 0 WHERE removed`,
    )
        .bind(list)
        .run();
}

// Le prochain chapitre à remplir (les commencés d'abord), null s'il n'y en a pas ou plus de place.
// Un chapitre qui rate est réessayé 1 h après, puis 4 h, 9 h… et abandonné après MAX_TRIES.
export async function nextToFill(env) {
    const row = await env.DB.prepare(
        `SELECT chapter_id, tries FROM cloud_chapters WHERE saved_at IS NULL AND NOT removed
         AND touched_at <= ?1 - tries * tries * 3600000 ORDER BY stored DESC, touched_at, chapter_id LIMIT 1`,
    )
        .bind(Date.now() - QUIET)
        .first();
    if (!row || (await usedBytes(env)) >= MAX_BYTES) return null;
    if (row.tries >= MAX_TRIES) {
        await remove(env, 'chapter_id = ?', row.chapter_id);
        return null;
    }
    await env.DB.prepare('UPDATE cloud_chapters SET tries = tries + 1, touched_at = ?2 WHERE chapter_id = ?1')
        .bind(row.chapter_id, Date.now())
        .run();
    return row.chapter_id;
}

// ---------------------------------------------------------------------------
// Retirer
// ---------------------------------------------------------------------------

// Efface de R2 les pages des chapitres retirés (where : lesquels). Leur taille compte jusque-là.
export async function clean(env, where = 'true', ...values) {
    const { results } = await env.DB.prepare(
        `SELECT chapter_id, pages FROM cloud_chapters WHERE removed AND pages > 0 AND ${where} LIMIT ${CLEAN_MAX}`,
    )
        .bind(...values)
        .all();
    if (!results.length) return;
    const keys = [];
    for (const row of results) {
        for (let n = 0; n < row.pages; n++) keys.push(pageKey(row.chapter_id, n));
    }
    for (let i = 0; i < keys.length; i += DELETE_MAX) await env.CLOUD.delete(keys.slice(i, i + DELETE_MAX));
    const ids = JSON.stringify(results.map((r) => r.chapter_id));
    const still = 'removed AND chapter_id IN (SELECT value FROM json_each(?))'; // pas ceux redemandés entre-temps
    await env.DB.batch([
        env.DB.prepare(`DELETE FROM cloud_pages WHERE chapter_id IN (SELECT chapter_id FROM cloud_chapters WHERE ${still})`).bind(ids),
        env.DB.prepare(`UPDATE cloud_chapters SET pages = 0, stored = 0, bytes = 0 WHERE ${still}`).bind(ids),
    ]);
}

// D'abord marqués (une page qui arrive en même temps est alors jetée), puis effacés.
async function remove(env, where, ...values) {
    await env.DB.prepare(`UPDATE cloud_chapters SET removed = 1, saved_at = NULL WHERE ${where}`)
        .bind(...values)
        .run();
    await clean(env, where, ...values);
}

// Retire ces chapitres d'une série ; toute la série s'il n'en reste pas.
export async function removeChapters(env, mangaId, ids) {
    await remove(env, 'manga_id = ? AND chapter_id IN (SELECT value FROM json_each(?))', mangaId, JSON.stringify(ids));
    const left = await env.DB.prepare('SELECT 1 FROM cloud_chapters WHERE manga_id = ? AND NOT removed').bind(mangaId).first();
    if (!left) await removeSeries(env, mangaId);
}

export async function removeSeries(env, mangaId) {
    await remove(env, 'manga_id = ?', mangaId);
    await env.CLOUD.delete(coverKey(mangaId));
    await env.DB.prepare('DELETE FROM cloud_covers WHERE manga_id = ?').bind(mangaId).run();
}

// ---------------------------------------------------------------------------
// Les listes
// ---------------------------------------------------------------------------

// Tout le cloud : la place prise, combien de chapitres attendent encore, et les séries (la dernière gardée d'abord).
export async function overview(env) {
    const { results } = await env.DB.prepare(
        `SELECT m.*, COUNT(*) AS saved, SUM(k.bytes) AS bytes FROM cloud_chapters k JOIN mangas m ON m.id = k.manga_id
         WHERE k.saved_at IS NOT NULL GROUP BY m.id ORDER BY MAX(k.saved_at) DESC`,
    ).all();
    const waiting = await env.DB.prepare(
        'SELECT COUNT(*) AS n FROM cloud_chapters WHERE saved_at IS NULL AND NOT removed',
    ).first('n');
    return { bytes: await usedBytes(env), waiting, series: results };
}

// La liste du site (list), plus les chapitres gardés qu'il n'a plus : à la place de leur jumeau (le même chapitre
// remis en ligne sous une autre clé), sinon rangés par numéro.
export async function keepSaved(env, mangaId, list) {
    const { results } = await env.DB.prepare(
        `SELECT c.key, c.name, c.number, c.source_order FROM chapters c JOIN cloud_chapters k ON k.chapter_id = c.id
         WHERE c.manga_id = ? AND k.saved_at IS NOT NULL ORDER BY c.source_order`,
    )
        .bind(mangaId)
        .all();
    const listed = new Set(list.map((c) => c.key)), saved = new Set(results.map((c) => c.key));
    const out = [...list];
    for (const c of results) {
        if (listed.has(c.key)) continue;
        const twin = out.findIndex((o) => o.number >= 0 && o.number === c.number && o.name === c.name && !saved.has(o.key));
        const after = c.number >= 0 ? out.findIndex((o) => o.number > c.number) : c.source_order - 1;
        if (twin >= 0) out[twin] = c;
        else out.splice(after < 0 ? out.length : after, 0, c);
    }
    return out;
}

// Les chapitres à moitié gardés que le site n'a plus : ils ne seront jamais complets.
export async function dropGone(env, mangaId) {
    await env.DB.prepare(
        `UPDATE cloud_chapters SET removed = 1 WHERE manga_id = ?1 AND saved_at IS NULL AND NOT removed
         AND chapter_id NOT IN (SELECT id FROM chapters WHERE manga_id = ?1)`,
    )
        .bind(mangaId)
        .run();
}
