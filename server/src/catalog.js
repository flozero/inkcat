// Les catalogues de livres (Project Gutenberg) et de livres audio (LibriVox, par archive.org) : du domaine public.
// search(q, lang, page) : { items: [{ key, title, author, detail }], more }, les plus demandés si q est vide ;
// files(item) : { folder, files: [{ name, url, size }] }, de quoi le télécharger (size 0 : inconnue).

import * as cheerio from 'cheerio';
import { USER_AGENT } from './http.js';

const PAGE = 25; // les résultats d'une page (celle de Gutenberg, imposée)

async function get(url) {
    const response = await fetch(url, { headers: { 'User-Agent': USER_AGENT } });
    if (!response.ok) throw new Error(`${new URL(url).host}: error ${response.status}`);
    return response;
}

// Un nom de fichier que la mémoire de la liseuse (FAT) accepte.
function safe(name) {
    return name.replace(/[\\/:*?"<>|\x00-\x1f]+/g, ' ').replace(/\s+/g, ' ').trim().slice(0, 100).replace(/^\.+|[ .]+$/g, '');
}

const named = (item) => safe(item.author ? `${item.title} - ${item.author}` : item.title) || item.key;

const gutenberg = {
    async search(q, lang, page) {
        const params = new URLSearchParams({ query: `${q} l.${lang}`.trim(), start_index: (page - 1) * PAGE + 1 });
        if (!q) params.set('sort_order', 'downloads');
        const $ = cheerio.load(await (await get(`https://www.gutenberg.org/ebooks/search.opds/?${params}`)).text(), { xml: true });
        const items = [];
        $('entry').each((_, entry) => {
            const key = $('id', entry).first().text().match(/\/ebooks\/(\d+)\.opds$/)?.[1];
            const author = $('content', entry).first().text().trim();
            if (!key) return; // « No records found », un lien vers une autre liste
            items.push({
                key,
                title: $('title', entry).first().text().replace(/( \([A-Z][a-z]+\))+$/, '').trim(), // la langue
                author: /^\d+ downloads$/.test(author) ? '' : author,
                detail: '',
            });
        });
        return { items, more: $('link[rel="next"]').length > 0 };
    },
    async files(item) {
        if (!/^\d+$/.test(item.key)) throw new Error('bad book');
        return { folder: '', files: [{ name: `${named(item)}.epub`, url: `https://www.gutenberg.org/ebooks/${item.key}.epub3.images`, size: 0 }] };
    },
};

const LANGUAGES = { en: '(eng OR en OR English)', fr: '(fre OR fra OR fr OR French)' };
const first = (value) => (Array.isArray(value) ? value[0] : value) || '';
const FORMATS = ['64Kbps MP3', '128Kbps MP3', 'VBR MP3']; // le plus léger d'abord : c'est une voix

// Le titre d'une piste sans son numéro ; le nom du fichier s'il manque, ou s'il est abîmé (« Ã© » : mal encodé).
function trackName(file) {
    const title = safe(String(file.title || '').replace(/^\d+\s*[-.:]\s*/, ''));
    return title && !/[ÃÂ]/.test(title) ? title : safe(file.name.replace(/\.mp3$/i, '')) || 'Track';
}

const librivox = {
    async search(q, lang, page) {
        const words = q.replace(/[^\p{L}\p{N}' ]+/gu, ' ').trim(); // sans les signes de la syntaxe de recherche
        const params = new URLSearchParams({
            q: `collection:librivoxaudio AND language:${LANGUAGES[lang]}${words ? ` AND (title:(${words}) OR creator:(${words}))` : ''}`,
            rows: PAGE,
            page,
            output: 'json',
        });
        for (const field of ['identifier', 'title', 'creator', 'runtime']) params.append('fl[]', field);
        params.append('sort[]', 'downloads desc');
        const { response } = await (await get(`https://archive.org/advancedsearch.php?${params}`)).json();
        return {
            items: response.docs.map((d) => ({
                key: d.identifier,
                title: String(first(d.title)),
                author: String(first(d.creator)),
                detail: String(first(d.runtime)),
            })),
            more: page * PAGE < response.numFound,
        };
    },
    async files(item) {
        if (!/^[\w.-]+$/.test(item.key)) throw new Error('bad audiobook');
        const all = (await (await get(`https://archive.org/metadata/${item.key}/files`)).json()).result || [];
        const format = FORMATS.find((f) => all.some((file) => file.format === f));
        const tracks = all.filter((file) => file.format === format);
        if (!format) throw new Error('no MP3 in this audiobook');
        tracks.sort((a, b) => (parseInt(a.track) || 0) - (parseInt(b.track) || 0) || a.name.localeCompare(b.name, 'en', { numeric: true }));
        const digits = Math.max(2, String(tracks.length).length);
        return {
            folder: named(item),
            files: tracks.map((file, i) => ({
                name: `${String(i + 1).padStart(digits, '0')} - ${trackName(file)}.mp3`,
                url: `https://archive.org/download/${item.key}/${file.name.split('/').map(encodeURIComponent).join('/')}`,
                size: Number(file.size) || 0,
            })),
        };
    },
};

// Où chercher, pour chaque sorte.
export const catalogs = { book: { source: 'gutenberg', ...gutenberg }, audio: { source: 'librivox', ...librivox } };
