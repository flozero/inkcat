// Le travail du cron (wrangler.toml, [triggers]) :
//   - les nouveaux chapitres des séries suivies (les bibliothèques des Kobo, syncLibrary) ;
//   - le cloud : les chapitres (cloud.js) et les livres (media.js) qu'un Kobo a demandé d'y garder ;
//   - la santé de chaque source : une liste, une série, ses chapitres, les pages d'un chapitre, une image.
// Le Kobo lit les deux : le nombre de chapitres (les badges), la santé (« Broken » dans la liste des sources).

import * as cloud from './cloud.js';
import * as db from './db.js';
import { chapterPages, refreshChapters } from './graphql.js';
import { fetchPage, savePages } from './images.js';
import { fillMedia } from './media.js';
import { sources } from './sources/index.js';
import { USER_AGENT } from './http.js';

const UPDATES_PER_RUN = 10; // séries revues par passage : sous la limite des sous-requêtes d'un Worker

export async function checkUpdates(env) {
    for (const m of await db.followedToCheck(env.DB, UPDATES_PER_RUN)) {
        try {
            const before = (await db.getChapters(env.DB, m.id)).length;
            const after = (await refreshChapters(env, m)).length;
            console.log(`updates: ${m.title}: ${before} → ${after}`);
        } catch (error) {
            console.log(`updates: ${m.title}: ${error.message}`);
        }
        await db.markChecked(env.DB, m.id);
    }
}

const REQUESTS_PER_RUN = 40; // sous la limite d'un Worker (50), qui laisse de quoi redemander des adresses
const LIST_REQUESTS = 2;     // au plus, pour les adresses des pages d'un chapitre
const PAGES_PER_SAVE = 10;   // gardées ensemble : moins d'écritures dans D1 (100 000 par jour)

// Prend des pages du chapitre id, avec budget requêtes au plus. Rend celles qui restent.
async function fillChapter(env, ctx, id, budget) {
    const chapter = await db.getChapter(env.DB, id);
    const { source, pages } = await chapterPages(env, chapter);
    const stored = await cloud.storedPages(env, id);
    const missing = pages.map((_, n) => n).filter((n) => !stored.has(n));
    const cost = source.report ? 2 : 1; // une image, et parfois son signalement
    const now = missing.slice(0, Math.floor((budget - LIST_REQUESTS) / cost));
    for (let i = 0; i < now.length; i += PAGES_PER_SAVE) {
        const images = [];
        for (const n of now.slice(i, i + PAGES_PER_SAVE)) images.push({ n, image: await fetchPage(env, ctx, chapter, n) });
        await savePages(env, chapter, images, 0);
    }
    console.log(`cloud: chapter ${id}: ${stored.size + now.length} of ${pages.length} pages`);
    return budget - LIST_REQUESTS - now.length * cost;
}

// Les livres demandés (media.js), puis les chapitres, un par un ; la suite au passage suivant.
export async function fillCloud(env, ctx) {
    if (!env.CLOUD) return;
    await cloud.clean(env);
    let budget = await fillMedia(env, REQUESTS_PER_RUN);
    while (budget > LIST_REQUESTS + 1) {
        const id = await cloud.nextToFill(env);
        if (!id) return;
        try {
            budget = await fillChapter(env, ctx, id, budget);
        } catch (error) {
            console.log(`cloud: chapter ${id}: ${error.message}`);
            return;
        }
    }
}

// Une étape du test : son nom part avec l'erreur (« chapters: HTTP 403 »).
async function step(name, run) {
    try {
        return await run();
    } catch (error) {
        throw new Error(`${name}: ${error.message}`);
    }
}

// Un chapitre qui a des pages : les TRIES derniers des TRIES premières séries
// (une série licenciée sans chapitre, une entrée vide en fin de liste ne sont pas des pannes).
const TRIES = 3;

async function checkSource(s) {
    const list = await step('popular', () => s.popular(1));
    const mangas = (list.mangas || []).slice(0, TRIES);
    if (!mangas.length) throw new Error('popular: empty');
    let pages = [];
    for (const m of mangas) {
        await step('details', () => s.manga(m.key));
        const chapters = await step('chapters', () => s.chapters(m.key));
        for (const c of chapters.slice(-TRIES).reverse()) {
            pages = await step('pages', () => s.pages(c.key));
            if (pages.length) break;
        }
        if (pages.length) break;
    }
    if (!pages.length) throw new Error('no chapter with pages');
    const page = typeof pages[0] === 'string' ? { url: pages[0] } : pages[0];
    await step('image', async () => {
        const response = await fetch(page.url, { headers: { 'User-Agent': USER_AGENT, ...(page.headers || {}) } });
        await response.body?.cancel();
        if (!response.ok) throw new Error(`HTTP ${response.status}`);
    });
}

export async function checkHealth(env) {
    for (const s of sources) {
        let error = null;
        try {
            await checkSource(s);
        } catch (e) {
            error = e.message.slice(0, 200);
        }
        console.log(`health: ${s.name}: ${error || 'ok'}`);
        await db.saveHealth(env.DB, s.id, !error, error);
    }
}
