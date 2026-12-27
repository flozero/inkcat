// Un petit Suwayomi pour Cloudflare Workers : ce dont l'app Mangas du Kobo a besoin.
//   POST /api/graphql                                    l'API (voir graphql.js)
//   GET  /api/v1/manga/<id>/thumbnail                    la couverture
//   GET  /api/v1/chapter/<id>/page/<n>                   une page (ou /api/v1/manga/<id>/chapter/<rang>/page/<n>)
//   POST /api/tts                                        une phrase lue (le texte en corps) : son brut, 24 kHz mono s16le
//        /api/backups…                                  les sauvegardes des liseuses (voir backups.js)
//        /api/media/…                                   les livres et les livres audio : la recherche, le cloud (voir media.js)
//   GET  /update/release, /update/files/<sha256>         les mises à jour de kobo-os (le Worker de releases/)
// Tout demande l'identifiant et le mot de passe (Basic) : AUTH_USER, AUTH_PASSWORD (secrets).
// Les images viennent du site de la source ; celles des chapitres du cloud sont dans R2 (cloud.js).

import { backups } from './backups.js';
import * as cloud from './cloud.js';
import * as db from './db.js';
import { runGraphql } from './graphql.js';
import { fetchCover, fetchPage, savePages } from './images.js';
import { media } from './media.js';
import { checkHealth, checkUpdates, fillCloud } from './cron.js';

const IMAGE_TTL = 7 * 24 * 3600;
const TTS_MODEL = '@cf/deepgram/aura-2-en';
const TTS_MAX = 2000; // caractères par demande
const HEALTH_CRON = '0 */6 * * *'; // les mêmes que dans wrangler.toml
const CLOUD_CRON = '* * * * *';

// Comparaison en temps constant (pour la même longueur).
function same(a, b) {
    if (a.length !== b.length) return false;
    let diff = 0;
    for (let i = 0; i < a.length; i++) diff |= a.charCodeAt(i) ^ b.charCodeAt(i);
    return diff === 0;
}

function authorized(request, env) {
    const header = request.headers.get('Authorization') || '';
    if (!header.startsWith('Basic ')) return false;
    let plain;
    try {
        plain = atob(header.slice(6).trim());
    } catch {
        return false;
    }
    const colon = plain.indexOf(':');
    if (colon < 0) return false;
    // Les deux comparaisons ont lieu, quoi qu'il arrive.
    const user = same(plain.slice(0, colon), env.AUTH_USER);
    const password = same(plain.slice(colon + 1), env.AUTH_PASSWORD);
    return user && password;
}

function text(status, message, headers = {}) {
    return new Response(message + '\n', { status, headers: { 'Content-Type': 'text/plain', ...headers } });
}

// Une image du site, à envoyer.
function send(image) {
    return new Response(image.bytes, {
        headers: { 'Content-Type': image.type, 'Cache-Control': `public, max-age=${IMAGE_TTL}`, 'Content-Length': String(image.bytes.length) },
    });
}

async function thumbnail(env, ctx, origin, mangaId) {
    const saved = await cloud.readCover(env, mangaId);
    if (saved) return saved;
    const key = `${origin}/__cache/thumbnail/${mangaId}`;
    const hit = await caches.default.match(key);
    if (hit) return hit;
    const m = await db.getManga(env.DB, mangaId);
    if (!m?.thumbnail) return text(404, 'no cover');
    const response = send(await fetchCover(m));
    ctx.waitUntil(caches.default.put(key, response.clone()));
    return response;
}

// Une page : du cloud si elle y est, sinon du site (et gardée au passage si son chapitre doit l'être, cloud.js).
async function page(env, ctx, chapter, n) {
    if (!chapter) return text(404, 'no such chapter');
    const saved = await cloud.readPage(env, chapter.id, n);
    if (saved) return saved;
    const image = await fetchPage(env, ctx, chapter, n);
    if (!image) return text(404, 'no such page');
    ctx.waitUntil(savePages(env, chapter, [{ n, image }], Date.now()).catch((error) => console.log(`cloud: ${error.message}`)));
    return send(image);
}

// Une phrase lue à voix haute, en son brut (pas de MP3 à décoder sur la liseuse).
async function tts(request, env) {
    const said = (await request.text()).trim().slice(0, TTS_MAX);
    if (!said) return text(400, 'no text');
    const audio = await env.AI.run(
        TTS_MODEL,
        { text: said, speaker: 'luna', encoding: 'linear16', container: 'none', sample_rate: 24000 },
        { returnRawResponse: true },
    );
    return new Response(audio.body, { headers: { 'Content-Type': 'audio/L16; rate=24000; channels=1' } });
}

export default {
    // Le cron (wrangler.toml) : la santé des sources à 0 h, 6 h, 12 h, 18 h ; le cloud toutes les minutes ;
    // les nouveaux chapitres deux fois par heure.
    async scheduled(event, env, ctx) {
        if (event.cron === HEALTH_CRON) ctx.waitUntil(checkHealth(env));
        else if (event.cron === CLOUD_CRON) ctx.waitUntil(fillCloud(env, ctx));
        else ctx.waitUntil(checkUpdates(env));
    },

    async fetch(request, env, ctx) {
        if (!env.AUTH_USER || !env.AUTH_PASSWORD) return text(503, 'AUTH_USER and AUTH_PASSWORD are not set');
        if (!authorized(request, env)) return text(401, 'unauthorized', { 'WWW-Authenticate': 'Basic realm="kobo"' });
        const url = new URL(request.url);
        const path = url.pathname.replace(/\/+$/, '');
        try {
            if (path === '/api/graphql') {
                if (request.method !== 'POST') return text(405, 'use POST');
                return await runGraphql(request, env);
            }
            if (path === '/api/tts') {
                if (request.method !== 'POST') return text(405, 'use POST');
                return await tts(request, env);
            }
            if (path.startsWith('/api/backups')) return await backups(request, env, path);
            if (path.startsWith('/api/media/')) return await media(request, env, url, path);
            if (request.method !== 'GET') return text(405, 'use GET');
            if (path.startsWith('/update/')) return await env.RELEASES.fetch(`${url.origin}${path.slice('/update'.length)}`);
            let m = path.match(/^\/api\/v1\/manga\/(\d+)\/thumbnail$/);
            if (m) return await thumbnail(env, ctx, url.origin, Number(m[1]));
            m = path.match(/^\/api\/v1\/manga\/(\d+)\/chapter\/(\d+)\/page\/(\d+)$/);
            if (m) return await page(env, ctx, await db.getChapterAt(env.DB, Number(m[1]), Number(m[2])), Number(m[3]));
            m = path.match(/^\/api\/v1\/chapter\/(\d+)\/page\/(\d+)$/);
            if (m) return await page(env, ctx, await db.getChapter(env.DB, Number(m[1])), Number(m[2]));
            return text(404, 'not found');
        } catch (error) {
            console.log('error:', error.stack || error);
            return text(502, error.message || 'error');
        }
    },
};
