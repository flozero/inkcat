// Les sauvegardes des liseuses (lib/backup.c), dans D1 :
//   GET  /api/backups             la liste, la plus récente d'abord
//   POST /api/backups             { device, name, hash, size } : en commence une, rend { id }
//   PUT  /api/backups/<id>/<n>    le morceau n (à partir de 0) de l'archive en base64
//   POST /api/backups/<id>/done   tout est là : elle compte, et les plus vieilles de cette liseuse s'effacent
//   GET  /api/backups/<id>/<n>    relire un morceau
// Un envoi coupé n'est jamais dans la liste (created_at NULL) et n'efface rien ; il s'efface au suivant.

const KEEP = 7; // par liseuse
const MAX_SIZE = 50 * 1024 * 1024; // l'archive, en octets (BACKUP_MAX, lib/backup_files.h)
const MAX_CHUNK = 1024 * 1024; // un morceau, en caractères (CHUNK, lib/backup.c)

function text(status, message) {
    return new Response(message + '\n', { status, headers: { 'Content-Type': 'text/plain' } });
}

async function list(db) {
    const { results } = await db
        .prepare('SELECT * FROM backups WHERE created_at IS NOT NULL ORDER BY created_at DESC, id DESC LIMIT 200')
        .all();
    return Response.json({ backups: results });
}

async function begin(request, db) {
    const { device, name, hash, size } = await request.json().catch(() => ({}));
    if (!/^[0-9a-f]{16}$/.test(device) || !/^[0-9a-f]{64}$/.test(hash) || typeof name !== 'string' || name.length > 64) {
        return text(400, 'bad backup');
    }
    if (!Number.isInteger(size) || size <= 0) return text(400, 'bad size');
    if (size > MAX_SIZE) return text(413, 'too big');
    const [, added] = await db.batch([
        db.prepare('DELETE FROM backups WHERE device = ? AND created_at IS NULL').bind(device), // un envoi coupé
        db.prepare('INSERT INTO backups (device, name, hash, size) VALUES (?, ?, ?, ?) RETURNING id').bind(device, name, hash, size),
    ]);
    return Response.json({ id: added.results[0].id });
}

// Seulement dans une sauvegarde pas encore finie.
async function putChunk(request, db, id, n) {
    if (Number(request.headers.get('Content-Length')) > MAX_CHUNK) return text(413, 'chunk too big');
    const data = await request.text();
    if (data.length > MAX_CHUNK) return text(413, 'chunk too big');
    const { meta } = await db
        .prepare(
            `INSERT INTO backup_chunks (backup, n, data)
             SELECT id, ?2, ?3 FROM backups WHERE id = ?1 AND created_at IS NULL
             ON CONFLICT (backup, n) DO UPDATE SET data = excluded.data`,
        )
        .bind(id, n, data)
        .run();
    return meta.changes ? text(200, 'ok') : text(404, 'no such upload');
}

async function getChunk(db, id, n) {
    const row = await db.prepare('SELECT data FROM backup_chunks WHERE backup = ? AND n = ?').bind(id, n).first();
    return row ? new Response(row.data) : text(404, 'no such chunk');
}

// Finie seulement si les morceaux se suivent et font la taille annoncée. Les vieilles s'effacent dans la même
// transaction : s'il manque un morceau, rien ne change.
async function finish(db, id) {
    const [finished] = await db.batch([
        db
            .prepare(
                `UPDATE backups SET created_at = ?2
                 WHERE id = ?1 AND created_at IS NULL
                 AND (SELECT SUM(length(data)) FROM backup_chunks WHERE backup = ?1) = (size + 2) / 3 * 4
                 AND (SELECT COUNT(*) = MAX(n) + 1 FROM backup_chunks WHERE backup = ?1)
                 RETURNING id`,
            )
            .bind(id, Date.now()),
        db
            .prepare(
                `DELETE FROM backups WHERE id IN (
                    SELECT id FROM backups
                    WHERE device = (SELECT device FROM backups WHERE id = ?1) AND created_at IS NOT NULL
                    ORDER BY created_at DESC, id DESC LIMIT -1 OFFSET ${KEEP})`,
            )
            .bind(id),
    ]);
    return finished.results.length ? text(200, 'ok') : text(409, 'incomplete');
}

export async function backups(request, env, path) {
    const { method } = request;
    if (path === '/api/backups') {
        if (method === 'GET') return list(env.DB);
        if (method === 'POST') return begin(request, env.DB);
        return text(405, 'use GET or POST');
    }
    const m = path.match(/^\/api\/backups\/(\d+)\/(\d{1,3}|done)$/);
    if (!m) return text(404, 'not found');
    const id = Number(m[1]);
    if (m[2] === 'done') return method === 'POST' ? finish(env.DB, id) : text(405, 'use POST');
    if (method === 'PUT') return putChunk(request, env.DB, id, Number(m[2]));
    if (method === 'GET') return getChunk(env.DB, id, Number(m[2]));
    return text(405, 'use GET or PUT');
}
