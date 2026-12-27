// MangaDex, par son API publique (https://api.mangadex.org/docs/), comme apps/mangas/mangadex.c :
// seulement les séries « safe » et « suggestive », une source par langue (français, anglais),
// les chapitres hébergés ailleurs (externalUrl) ou sans page ignorés.
// Limites de MangaDex : 5 requêtes par seconde sur l'API, 40 par minute sur /at-home.

import { getJson, spacing, USER_AGENT } from '../http.js';

const API = 'https://api.mangadex.org';
const PER_PAGE = 20;
const RATINGS = 'contentRating[]=safe&contentRating[]=suggestive';

const api = spacing(250);
const atHome = spacing(1600);

function get(path, ttl) {
    return getJson(API + path, { ttl, throttle: path.startsWith('/at-home') ? atHome : api, label: 'MangaDex' });
}

// Dans { en: '…', fr: '…' } : la langue voulue, sinon l'anglais, sinon la première.
function localized(object, lang) {
    if (!object) return '';
    return object[lang] || object.en || Object.values(object)[0] || '';
}

function title(attributes, lang) {
    if (attributes.title?.en) return attributes.title.en;
    for (const wanted of [lang, 'en']) {
        const alt = (attributes.altTitles || []).find((t) => t[wanted]);
        if (alt) return alt[wanted];
    }
    return localized(attributes.title, 'en');
}

// La description est en Markdown : on enlève le gras et les liens, et la fin après « --- » (des liens).
function plain(text) {
    return text
        .split(/\n-{3,}/)[0]
        .replace(/\[([^\]]*)\]\([^)]*\)/g, '$1')
        .replace(/[*_]{1,3}/g, '')
        .trim();
}

// Les genres : les tags, plus l'origine (Manhwa, Manhua) qui dit au Kobo de lire en vertical.
function genres(attributes) {
    const list = (attributes.tags || []).map((tag) => tag.attributes?.name?.en).filter(Boolean);
    const origin = { ko: 'Manhwa', zh: 'Manhua', 'zh-hk': 'Manhua', ja: 'Manga' }[attributes.originalLanguage];
    if (origin) list.unshift(origin);
    return list;
}

function cover(manga) {
    const art = (manga.relationships || []).find((r) => r.type === 'cover_art');
    const file = art?.attributes?.fileName;
    return file ? `https://uploads.mangadex.org/covers/${manga.id}/${file}.256.jpg` : null;
}

function series(manga, lang) {
    const a = manga.attributes || {};
    return {
        key: manga.id,
        title: title(a, lang),
        thumbnail: cover(manga),
        description: plain(localized(a.description, lang)),
        genre: genres(a),
    };
}

function make(lang, id) {
    async function list(order, page) {
        const offset = (page - 1) * PER_PAGE;
        const root = await get(
            `/manga?${order}&limit=${PER_PAGE}&offset=${offset}&includes[]=cover_art&${RATINGS}` +
                `&hasAvailableChapters=true&availableTranslatedLanguage[]=${lang}`,
            600,
        );
        const end = offset + PER_PAGE;
        return {
            mangas: root.data.map((m) => series(m, lang)),
            hasNextPage: end < root.total && end < 10000, // l'API ne va pas plus loin
        };
    }

    return {
        id,
        name: 'MangaDex',
        lang,
        nsfw: false,
        supportsLatest: true,
        pagesTtl: 600, // l'adresse du serveur at-home vaut 15 minutes

        popular: (page) => list('order[followedCount]=desc', page),
        latest: (page) => list('order[latestUploadedChapter]=desc', page),
        search: (query, page) => list(`title=${encodeURIComponent(query)}&order[relevance]=desc`, page),

        async manga(key) {
            const root = await get(`/manga/${encodeURIComponent(key)}?includes[]=cover_art`, 3600);
            const { key: _, ...details } = series(root.data, lang);
            return details;
        },

        // 500 chapitres par appel : une série de 2000 chapitres fait 4 appels (loin de la limite du Worker).
        async chapters(key) {
            const out = [];
            let last = null;
            for (let offset = 0, total = 1; offset < total; ) {
                const root = await get(
                    `/manga/${encodeURIComponent(key)}/feed?translatedLanguage[]=${lang}` +
                        `&order[chapter]=asc&order[volume]=asc&limit=500&offset=${offset}` +
                        `&includeExternalUrl=0&includeEmptyPages=0`,
                    300,
                );
                total = root.total;
                if (!root.data.length) break;
                offset += root.data.length;
                for (const chapter of root.data) {
                    const a = chapter.attributes;
                    if (a.externalUrl || a.pages <= 0 || a.isUnavailable) continue;
                    // Plusieurs équipes traduisent parfois le même chapitre : on garde le premier.
                    if (a.chapter && a.chapter === last) continue;
                    last = a.chapter;
                    const label = a.chapter ? `Chapter ${a.chapter}` : a.volume ? `Volume ${a.volume}` : 'Oneshot';
                    out.push({
                        key: chapter.id,
                        name: a.title ? `${label}: ${a.title}` : label,
                        number: a.chapter && !isNaN(parseFloat(a.chapter)) ? parseFloat(a.chapter) : -1,
                    });
                }
            }
            return out;
        },

        async pages(chapterKey) {
            const root = await get(`/at-home/server/${encodeURIComponent(chapterKey)}`, 0);
            const { hash, data } = root.chapter || {};
            if (!root.baseUrl || !hash || !data?.length) throw new Error('MangaDex: this chapter has no page');
            return data.map((file) => ({ url: `${root.baseUrl}/data/${hash}/${file}` }));
        },

        // MangaDex demande de signaler chaque image venue d'un serveur at-home (pas de *.mangadex.org).
        async report(url, ok, bytes, ms, cached) {
            if (new URL(url).hostname.endsWith('mangadex.org')) return;
            await fetch('https://api.mangadex.network/report', {
                method: 'POST',
                headers: { 'User-Agent': USER_AGENT, 'Content-Type': 'application/json' },
                body: JSON.stringify({ url, success: ok, bytes, duration: ms, cached }),
            }).catch(() => {});
        },
    };
}

// Les identifiants : fixes, les séries de la base y sont rattachées.
export default [make('fr', '2499283573021220001'), make('en', '2499283573021220002')];
