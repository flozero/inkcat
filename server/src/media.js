// Les livres (kind « book ») et les livres audio (« audio ») : la recherche (catalog.js) et le cloud, partagé entre
// les Kobo comme celui des mangas (cloud.js), dans la même place.
//   GET  /api/media/search?kind&q&lang&page   { items, more }
//   GET  /api/media/cloud?kind                { items, bytes, maxBytes }
//   GET  /api/media/files?kind&source&key&title&author   { folder, files } : url commence par / s'il est dans le cloud
//   POST /api/media/save { kind, source, key, title, author, detail }   { full, already } : le cron va le prendre
//   POST /api/media/remove { kind, source, key }
//   PUT  /api/media/upload?kind&key&title&author&folder&name&n&count   un fichier de la liseuse
//   GET  /api/media/<id>/<n>                  un fichier du cloud
// Un item : { source, key, title, author, detail, cloud } ; cloud : no, waiting ou saved.

import { catalogs } from './catalog.js';
import { MAX_BYTES, usedBytes } from './cloud.js';
import { USER_AGENT } from './http.js';

const FILE_MAX = 100e6;     // un fichier ; aussi la limite d'un envoi à un Worker
const RUN_MS = 45e3;        // un passage du cron s'arrête avant le suivant
const LEASE_MS = 3 * 60e3;  // pendant qu'un passage prend un fichier, les autres n'y touchent pas
const MAX_TRIES = 8;        // comme les mangas : 1 h après, puis 4 h, 9 h…
const FILE_REQUESTS = 3;    // archive.org redirige

const fileKey = (id, n) => `media/${id}/${n}`;

function text(status, message) {
    return new Response(message + '\n', { status, headers: { 'Content-Type': 'text/plain' } });
}

function find(env, { kind, source, key }) {
    return env.DB.prepare('SELECT * FROM media WHERE kind = ? AND source = ? AND key = ?').bind(kind, source, key).first();
}

async function rows(env, kind) {
    return (await env.DB.prepare('SELECT * FROM media WHERE kind = ? ORDER BY title').bind(kind).all()).results;
}

function item(m) {
    const { source, key, title, author, detail } = m;
    return { source, key, title, author, detail, cloud: m.saved_at ? 'saved' : 'waiting' };
}

async function search(env, params, kind) {
    const page = Math.max(1, Number(params.get('page')) || 1), lang = params.get('lang') === 'fr' ? 'fr' : 'en';
    const catalog = catalogs[kind];
    const [found, known] = await Promise.all([catalog.search((params.get('q') || '').slice(0, 200).trim(), lang, page), rows(env, kind)]);
    const states = new Map(known.filter((m) => m.source === catalog.source).map((m) => [m.key, item(m).cloud]));
    const items = found.items.map((i) => ({ source: catalog.source, ...i, cloud: states.get(i.key) || 'no' }));
    return Response.json({ items, more: found.more });
}

async function listCloud(env, kind) {
    return Response.json({ items: (await rows(env, kind)).map(item), bytes: await usedBytes(env), maxBytes: MAX_BYTES });
}

// De quoi télécharger un item : du cloud s'il y est, sinon de sa source.
async function files(env, wanted) {
    const m = await find(env, wanted);
    if (m?.saved_at) {
        return { folder: m.folder, files: JSON.parse(m.files).map((f, n) => ({ name: f.name, size: f.size, url: `/api/media/${m.id}/${n}` })) };
    }
    if (wanted.source !== catalogs[wanted.kind].source) throw new Error('not in the cloud');
    return catalogs[wanted.kind].files(wanted);
}

async function save(env, wanted) {
    if (await find(env, wanted)) return { full: false, already: true };
    if (wanted.source !== catalogs[wanted.kind].source) throw new Error('unknown source');
    const list = await catalogs[wanted.kind].files(wanted);
    const size = list.files.reduce((sum, f) => sum + f.size, 0);
    if ((await usedBytes(env)) + size > MAX_BYTES) return { full: true };
    await env.DB.prepare(
        `INSERT INTO media (kind, source, key, title, author, detail, folder, files) VALUES (?, ?, ?, ?, ?, ?, ?, ?)
         ON CONFLICT (kind, source, key) DO NOTHING`,
    )
        .bind(wanted.kind, wanted.source, wanted.key, wanted.title, wanted.author, wanted.detail, list.folder, JSON.stringify(list.files))
        .run();
    return { full: false };
}

// La ligne d'abord : un fichier que le cron prend en même temps est alors jeté (fill).
async function remove(env, wanted) {
    const m = await env.DB.prepare('DELETE FROM media WHERE kind = ? AND source = ? AND key = ? RETURNING id, files')
        .bind(wanted.kind, wanted.source, wanted.key)
        .first();
    if (m) await env.CLOUD.delete(JSON.parse(m.files).map((_, n) => fileKey(m.id, n)));
}

// Un fichier de la liseuse, le n-ième des count du livre (les livres audio en ont plusieurs) : le premier remplace ce
// qui avait été envoyé avant sous ce nom, le dernier rend le livre complet.
async function upload(request, env, params, wanted) {
    const size = Number(request.headers.get('Content-Length')), name = params.get('name') || '';
    const n = Number(params.get('n')) || 0, last = n + 1 >= Number(params.get('count'));
    if (!wanted.key || !name || name.length > 255 || /[\\/]/.test(name)) return text(400, 'bad name');
    if (!size) return text(411, 'no size');
    if (size > FILE_MAX) return text(413, 'too big');
    if ((await usedBytes(env)) + size > MAX_BYTES) return text(507, 'cloud full');
    wanted.source = 'upload';
    if (n === 0) {
        await remove(env, wanted);
        await env.DB.prepare(`INSERT INTO media (kind, source, key, title, author, folder, files) VALUES (?, 'upload', ?, ?, ?, ?, '[]')`)
            .bind(wanted.kind, wanted.key, wanted.title || wanted.key, wanted.author, params.get('folder') || '')
            .run();
    }
    const m = await find(env, wanted);
    if (m?.stored !== n) return text(409, 'start again');
    const object = await env.CLOUD.put(fileKey(m.id, n), request.body);
    const { meta } = await env.DB.prepare(
        `UPDATE media SET files = json_insert(files, '$[#]', json(?3)), stored = ?2 + 1, bytes = bytes + ?4, saved_at = ?5 WHERE id = ?1 AND stored = ?2`,
    )
        .bind(m.id, n, JSON.stringify({ name, size: object.size }), object.size, last ? Date.now() : null)
        .run();
    if (!meta.changes) await env.CLOUD.delete(fileKey(m.id, n)); // retiré pendant ce temps
    return meta.changes ? text(200, 'ok') : text(409, 'start again');
}

async function readFile(env, id, n) {
    const object = await env.CLOUD?.get(fileKey(id, n));
    return object ? new Response(object.body, { headers: { 'Content-Length': String(object.size) } }) : text(404, 'no such file');
}

export async function media(request, env, url, path) {
    const m = path.match(/^\/api\/media\/(\d+)\/(\d+)$/);
    if (m) return request.method === 'GET' ? readFile(env, Number(m[1]), Number(m[2])) : text(405, 'use GET');
    const action = `${request.method} ${path.slice('/api/media/'.length)}`;
    const params = url.searchParams;
    const wanted = request.method === 'POST' ? await request.json() : Object.fromEntries(params);
    for (const key of ['source', 'key', 'title', 'author', 'detail']) wanted[key] = String(wanted[key] ?? '').slice(0, 300);
    if (!Object.hasOwn(catalogs, wanted.kind)) return text(400, 'bad kind');
    if (action === 'GET search') return search(env, params, wanted.kind);
    if (action === 'GET files') return Response.json(await files(env, wanted));
    if (!env.CLOUD) return text(503, 'no cloud on this server');
    if (action === 'GET cloud') return listCloud(env, wanted.kind);
    if (action === 'POST save') return Response.json(await save(env, wanted));
    if (action === 'POST remove') {
        await remove(env, wanted);
        return Response.json({});
    }
    if (action === 'PUT upload') return upload(request, env, params, wanted);
    return text(404, 'not found');
}

// ---------------------------------------------------------------------------
// Le cron : prend les fichiers des livres demandés, un par un, sans les garder en mémoire
// ---------------------------------------------------------------------------

async function nextToFill(env) {
    const m = await env.DB.prepare(
        `SELECT * FROM media WHERE saved_at IS NULL AND source != 'upload' AND next_at <= ? ORDER BY stored DESC, id LIMIT 1`,
    )
        .bind(Date.now())
        .first();
    if (m && m.tries >= MAX_TRIES) {
        await remove(env, m);
        return null;
    }
    return m;
}

// Le fichier n du livre m. Rend 1 s'il est gardé, 0 si le livre a été retiré pendant ce temps.
async function storeFile(env, m, file, n, last) {
    const response = await fetch(file.url, { headers: { 'User-Agent': USER_AGENT } });
    const announced = Number(response.headers.get('Content-Length'));
    if (!response.ok || announced > FILE_MAX) {
        await response.body?.cancel();
        throw new Error(response.ok ? 'file too big' : `error ${response.status}`);
    }
    // R2 veut connaître la taille d'avance : sans elle, le fichier passe par la mémoire (un livre).
    const object = await env.CLOUD.put(fileKey(m.id, n), announced ? response.body : await response.arrayBuffer());
    if (announced && object.size !== announced) throw new Error('cut short');
    const { meta } = await env.DB.prepare(
        `UPDATE media SET stored = ?2 + 1, bytes = bytes + ?3, tries = 0, next_at = ?4, saved_at = ?5 WHERE id = ?1 AND stored = ?2`,
    )
        .bind(m.id, n, object.size, Date.now() + LEASE_MS, last ? Date.now() : null)
        .run();
    if (!meta.changes) await env.CLOUD.delete(fileKey(m.id, n));
    return meta.changes;
}

// Rend ce qui reste de budget (des requêtes), pour les mangas.
export async function fillMedia(env, budget) {
    const start = Date.now();
    while (budget >= FILE_REQUESTS && Date.now() - start < RUN_MS) {
        const m = await nextToFill(env);
        if (!m) break;
        if ((await usedBytes(env)) >= MAX_BYTES) break;
        const list = JSON.parse(m.files), later = (m.tries + 1) ** 2 * 3600e3;
        await env.DB.prepare('UPDATE media SET tries = tries + 1, next_at = ?2 WHERE id = ?1').bind(m.id, Date.now() + later).run();
        try {
            let n = m.stored;
            for (; n < list.length && budget >= FILE_REQUESTS && Date.now() - start < RUN_MS; n++) {
                budget -= FILE_REQUESTS;
                if (!(await storeFile(env, m, list[n], n, n === list.length - 1))) break;
            }
            await env.DB.prepare('UPDATE media SET next_at = 0 WHERE id = ? AND tries = 0').bind(m.id).run();
            console.log(`cloud: ${m.title}: ${n} of ${list.length} files`);
        } catch (error) {
            console.log(`cloud: ${m.title}: ${error.message}`);
        }
    }
    return budget;
}
