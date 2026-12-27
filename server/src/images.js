// Une image du site, prise en entier avant d'être rendue : jamais à moitié sur le Kobo ni dans le cloud.

import * as cloud from './cloud.js';
import * as db from './db.js';
import { chapterPages } from './graphql.js';
import { USER_AGENT } from './http.js';
import { findSource } from './sources/index.js';

const IMAGE_MAX = 40e6; // comme sur le Kobo ; un Worker a 128 Mo de mémoire
const TAIL = 1024;      // la fin d'un fichier : son marqueur de fin est dedans

// Des octets en texte, un caractère chacun (les seuls qui changent, de 0x80 à 0x9f, ne sont pas cherchés).
const latin = new TextDecoder('latin1');

// Le type d'après le contenu (ce que le Kobo sait lire), et si le fichier va jusqu'à sa fin.
export function inspect(bytes) {
    const head = latin.decode(bytes.subarray(0, 12)), tail = latin.decode(bytes.subarray(-TAIL));
    if (head.startsWith('\xff\xd8\xff')) return { type: 'image/jpeg', whole: tail.includes('\xff\xd9') };
    if (head.startsWith('PNG', 1)) return { type: 'image/png', whole: tail.includes('IEND') };
    if (head.startsWith('RIFF') && head.endsWith('WEBP')) {
        const size = new DataView(bytes.buffer, bytes.byteOffset).getUint32(4, true) + 8;
        return { type: 'image/webp', whole: bytes.length >= size };
    }
    return { type: null, whole: false };
}

// L'image à cette adresse : { bytes, type, whole, cached }. whole : entière et d'un type connu, on peut la garder.
// Une erreur si le site refuse, coupe en route ou rend autre chose qu'une image.
export async function fetchImage(url, headers = {}) {
    const response = await fetch(url, { headers: { 'User-Agent': USER_AGENT, ...headers } });
    const announced = response.headers.get('Content-Encoding') ? null : response.headers.get('Content-Length');
    if (!response.ok || Number(announced) > IMAGE_MAX) {
        await response.body?.cancel();
        throw new Error(response.ok ? 'image too big' : `error ${response.status}`);
    }
    const bytes = new Uint8Array(await response.arrayBuffer());
    if (announced !== null && Number(announced) !== bytes.length) throw new Error('image cut short');
    const { type, whole } = inspect(bytes);
    const said = response.headers.get('Content-Type') || '';
    if (!type && !said.startsWith('image/')) throw new Error('not an image');
    if (type && !whole && announced === null) throw new Error('image cut short');
    return { bytes, type: type || said, whole, cached: !!response.headers.get('X-Cache')?.startsWith('HIT') };
}

// La page n du chapitre, depuis le site : l'image, et count, le nombre de pages. null si elle n'existe pas.
export async function fetchPage(env, ctx, chapter, n) {
    // Les adresses gardées peuvent avoir expiré : une seconde fois avec des adresses neuves.
    for (const force of [false, true]) {
        const { source, pages } = await chapterPages(env, chapter, force);
        const p = pages[n];
        if (!p) return null;
        const start = Date.now();
        let image = null, error;
        try {
            image = await fetchImage(p.url, p.headers);
        } catch (e) {
            error = e;
        }
        if (source.report) {
            ctx.waitUntil(source.report(p.url, !!image, image?.bytes.length || 0, Date.now() - start, image?.cached || false));
        }
        if (image) return { ...image, count: pages.length };
        if (force) throw new Error(`page: ${error.message}`);
    }
}

export function fetchCover(m) {
    return fetchImage(m.thumbnail, findSource(m.source)?.thumbnailHeaders);
}

// Garde des pages ([{ n, image }], cloud.storePages) ; la dernière du chapitre : la couverture de la série aussi.
export async function savePages(env, chapter, pages, touched) {
    if (!(await cloud.storePages(env, chapter, pages[0].image.count, pages, touched))) return;
    const m = await db.getManga(env.DB, chapter.manga_id);
    if (m?.thumbnail && !(await cloud.hasCover(env, m.id))) await cloud.storeCover(env, m.id, await fetchCover(m));
}
