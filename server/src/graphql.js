// L'API GraphQL de Suwayomi, réduite à ce que le Kobo demande (apps/mangas/suwayomi.c),
// avec les mêmes noms et les mêmes formes de réponse.

import { buildSchema, graphql } from 'graphql';
import * as cloud from './cloud.js';
import * as db from './db.js';
import { findSource, sources } from './sources/index.js';

const schema = buildSchema(`
  scalar LongString

  enum FetchSourceMangaType { SEARCH POPULAR LATEST }
  enum SourceContentWarning { SAFE MIXED NSFW }

  type SourceType {
    id: LongString!
    name: String!
    displayName: String!
    lang: String!
    isNsfw: Boolean!
    contentWarning: SourceContentWarning!
    supportsLatest: Boolean!
    supportsGenre: Boolean!
    iconUrl: String!
    health: SourceHealth
  }
  type SourceHealth { ok: Boolean! error: String checkedAt: Float! }
  type SourceNodeList { nodes: [SourceType!]! totalCount: Int! }

  type MangaType {
    id: Int!
    sourceId: LongString!
    url: String!
    title: String!
    description: String
    thumbnailUrl: String
    genre: [String!]!
    initialized: Boolean!
    inLibrary: Boolean!
    source: SourceType
    chapters: ChapterNodeList!
    chapterCount: Int!
  }

  type ChapterType {
    id: Int!
    mangaId: Int!
    url: String!
    name: String!
    chapterNumber: Float!
    sourceOrder: Int!
    pageCount: Int!
    isDownloaded: Boolean!
    cloudWaiting: Boolean!
  }
  type ChapterNodeList { nodes: [ChapterType!]! totalCount: Int! }

  type CloudSeries { manga: MangaType! chapters: Int! bytes: Float! }
  type Cloud { bytes: Float! maxBytes: Float! waiting: Int! series: [CloudSeries!]! }
  input CloudChaptersInput { id: Int! chapters: [Int!]! }

  type Query {
    cloud: Cloud!
    sources: SourceNodeList!
    source(id: LongString!): SourceType!
    manga(id: Int!): MangaType!
    chapter(id: Int!): ChapterType!
  }

  input FetchSourceMangaInput {
    clientMutationId: String
    source: LongString!
    type: FetchSourceMangaType!
    page: Int!
    query: String
    genre: String
  }
  type FetchSourceMangaPayload { clientMutationId: String hasNextPage: Boolean! mangas: [MangaType!]! }

  input FetchMangaAndChaptersInput {
    clientMutationId: String
    id: Int!
    fetchManga: Boolean = true
    fetchChapters: Boolean = true
  }
  type FetchMangaAndChaptersPayload { clientMutationId: String manga: MangaType! chapters: [ChapterType!]! }

  input FetchMangaInput { clientMutationId: String id: Int! }
  type FetchMangaPayload { clientMutationId: String manga: MangaType! }

  input FetchChaptersInput { clientMutationId: String mangaId: Int! }
  type FetchChaptersPayload { clientMutationId: String chapters: [ChapterType!]! }

  input FetchChapterPagesInput { clientMutationId: String chapterId: Int! }
  type FetchChapterPagesPayload { clientMutationId: String pages: [String!]! chapter: ChapterType! }

  type Mutation {
    syncLibrary(ids: [Int!]!): [MangaType!]!
    syncCloud(series: [CloudChaptersInput!]!): Cloud!
    saveToCloud(chapters: [Int!]!): Cloud!
    removeFromCloud(id: Int!, chapters: [Int!]): Cloud!
    fetchSourceManga(input: FetchSourceMangaInput!): FetchSourceMangaPayload
    fetchMangaAndChapters(input: FetchMangaAndChaptersInput!): FetchMangaAndChaptersPayload
    fetchManga(input: FetchMangaInput!): FetchMangaPayload
    fetchChapters(input: FetchChaptersInput!): FetchChaptersPayload
    fetchChapterPages(input: FetchChapterPagesInput!): FetchChapterPagesPayload
  }
`);

// ---------------------------------------------------------------------------
// Les objets rendus : des champs simples, ou des fonctions pour ce qui coûte une requête
// ---------------------------------------------------------------------------

function sourceType(s, health) {
    const h = health?.get(s.id);
    return {
        health: h ? { ok: !!h.ok, error: h.error, checkedAt: h.checked_at } : null,
        id: s.id,
        name: s.name,
        displayName: `${s.name} (${s.lang.toUpperCase()})`,
        lang: s.lang,
        isNsfw: !!s.nsfw,
        contentWarning: s.nsfw ? 'NSFW' : 'SAFE',
        supportsLatest: !!s.supportsLatest,
        supportsGenre: !!s.genre,
        iconUrl: '',
    };
}

function sourceOf(id) {
    const s = findSource(id);
    if (!s) throw new Error(`Source ${id} not found`);
    return s;
}

function chapterType(c, pageCount = 0) {
    return {
        id: c.id,
        mangaId: c.manga_id,
        url: c.key,
        name: c.name,
        chapterNumber: c.number,
        sourceOrder: c.source_order,
        pageCount: c.pages ? JSON.parse(c.pages).length : pageCount,
        isDownloaded: !!c.saved_at, // complet dans le cloud
        cloudWaiting: !!c.cloud_waiting, // demandé, pas encore complet
    };
}

function mangaType(m, env) {
    const s = findSource(m.source);
    return {
        id: m.id,
        sourceId: m.source,
        url: m.key,
        title: m.title,
        description: m.description,
        thumbnailUrl: m.thumbnail ? `/api/v1/manga/${m.id}/thumbnail` : null,
        genre: m.genre,
        initialized: m.initialized,
        inLibrary: false,
        source: s ? sourceType(s) : null,
        chapterCount: async () => m.chapter_count ?? (await db.getChapters(env.DB, m.id)).length,
        chapters: async () => {
            const nodes = (await db.getChapters(env.DB, m.id)).map((c) => chapterType(c));
            return { nodes, totalCount: nodes.length };
        },
    };
}

async function mangaRow(env, id) {
    const m = await db.getManga(env.DB, id);
    if (!m) throw new Error(`Manga ${id} not found`);
    return m;
}

async function refreshManga(env, m) {
    return db.saveDetails(env.DB, m.id, await sourceOf(m.source).manga(m.key));
}

// Les chapitres du site, et ceux du cloud qu'il n'a plus.
export async function refreshChapters(env, m) {
    const list = await sourceOf(m.source).chapters(m.key);
    if (!list.length) throw new Error('no chapter on the site');
    const saved = await db.saveChapters(env.DB, m.id, await cloud.keepSaved(env, m.id, list));
    await cloud.dropGone(env, m.id);
    return saved.map((c) => chapterType(c));
}

// Pareil, ou les chapitres déjà connus si le site ne répond pas.
async function currentChapters(env, m) {
    try {
        return await refreshChapters(env, m);
    } catch (error) {
        const known = await db.getChapters(env.DB, m.id);
        if (!known.length) throw error;
        console.log(`${m.title}: ${error.message}`);
        return known.map((c) => chapterType(c));
    }
}

async function cloudType(env) {
    if (!env.CLOUD) throw new Error('no cloud on this server');
    const { bytes, waiting, series } = await cloud.overview(env);
    return {
        bytes,
        maxBytes: cloud.MAX_BYTES,
        waiting,
        series: series.map((m) => ({ manga: mangaType(db.manga(m), env), chapters: m.saved, bytes: m.bytes })),
    };
}

// Les adresses des images d'un chapitre : gardées dans D1 tant qu'elles sont bonnes (pagesTtl),
// sinon redemandées à la source (force : toujours). Rend [{ url, headers }].
export async function chapterPages(env, chapter, force = false) {
    const m = await mangaRow(env, chapter.manga_id);
    const s = sourceOf(m.source);
    const ttl = (s.pagesTtl ?? 600) * 1000;
    if (!force && chapter.pages && Date.now() - chapter.pages_at < ttl) return { source: s, pages: JSON.parse(chapter.pages) };
    const pages = (await s.pages(chapter.key)).map((p) => (typeof p === 'string' ? { url: p } : p));
    await db.savePages(env.DB, chapter.id, pages);
    chapter.pages = JSON.stringify(pages), chapter.pages_at = Date.now();
    return { source: s, pages };
}

const root = {
    sources: async (_, { env }) => {
        const health = await db.getHealth(env.DB);
        return { nodes: sources.map((s) => sourceType(s, health)), totalCount: sources.length };
    },

    // La bibliothèque du Kobo : le cron revoit les chapitres de ces séries (cron.js). Rend leur nombre de chapitres.
    syncLibrary: async ({ ids }, { env }) => (await db.setFollowed(env.DB, ids)).map((m) => mangaType(m, env)),
    source: ({ id }) => sourceType(sourceOf(id)),

    // L'app jusqu'au 27 décembre 2026 : elle envoie ses téléchargements, qui ne vont plus dans le cloud tout seuls.
    syncCloud: (_, { env }) => cloudType(env),
    cloud: (_, { env }) => cloudType(env),
    saveToCloud: async ({ chapters }, { env }) => {
        if (!env.CLOUD) throw new Error('no cloud on this server');
        await cloud.want(env, chapters);
        return cloudType(env);
    },
    // Ces chapitres, ou toute la série.
    removeFromCloud: async ({ id, chapters }, { env }) => {
        if (chapters) await cloud.removeChapters(env, id, chapters);
        else await cloud.removeSeries(env, id);
        return cloudType(env);
    },

    manga: async ({ id }, { env }) => mangaType(await mangaRow(env, id), env),

    chapter: async ({ id }, { env }) => {
        const c = await db.getChapter(env.DB, id);
        if (!c) throw new Error(`Chapter ${id} not found`);
        return chapterType(c);
    },

    fetchSourceManga: async ({ input }, { env }) => {
        const s = sourceOf(input.source);
        const page = Math.max(1, input.page);
        let result;
        if (input.genre) {
            if (!s.genre) throw new Error(`${s.name} has no genres`);
            result = await s.genre(input.genre, page, { latest: input.type === 'LATEST', query: input.query });
        } else if (input.type === 'SEARCH') result = await s.search(input.query || '', page);
        else if (input.type === 'LATEST') {
            if (!s.supportsLatest) throw new Error(`${s.name} has no Latest list`);
            result = await s.latest(page);
        } else result = await s.popular(page);
        const rows = await db.saveMangas(env.DB, s.id, result.mangas);
        return {
            clientMutationId: input.clientMutationId,
            hasNextPage: !!result.hasNextPage,
            mangas: rows.map((m) => mangaType(m, env)),
        };
    },

    fetchMangaAndChapters: async ({ input }, { env }) => {
        let m = await mangaRow(env, input.id);
        if (input.fetchManga) m = await refreshManga(env, m);
        const chapters = input.fetchChapters
            ? await currentChapters(env, m)
            : (await db.getChapters(env.DB, m.id)).map((c) => chapterType(c));
        return { clientMutationId: input.clientMutationId, manga: mangaType(m, env), chapters };
    },

    fetchManga: async ({ input }, { env }) => ({
        clientMutationId: input.clientMutationId,
        manga: mangaType(await refreshManga(env, await mangaRow(env, input.id)), env),
    }),

    fetchChapters: async ({ input }, { env }) => ({
        clientMutationId: input.clientMutationId,
        chapters: await currentChapters(env, await mangaRow(env, input.mangaId)),
    }),

    fetchChapterPages: async ({ input }, { env }) => {
        const c = await db.getChapter(env.DB, input.chapterId);
        if (!c) throw new Error(`Chapter ${input.chapterId} not found`);
        // Complet dans le cloud : sans demander au site. Les adresses vont par identifiant : le rang d'un
        // chapitre peut changer entre deux pages.
        const count = c.saved_at ? c.saved_pages : (await chapterPages(env, c)).pages.length;
        return {
            clientMutationId: input.clientMutationId,
            pages: Array.from({ length: count }, (_, n) => `/api/v1/chapter/${c.id}/page/${n}`),
            chapter: chapterType(c, count),
        };
    },
};

export async function runGraphql(request, env) {
    let body;
    try {
        body = await request.json();
    } catch {
        return Response.json({ errors: [{ message: 'expected a JSON body' }] }, { status: 400 });
    }
    const result = await graphql({
        schema,
        source: body.query || '',
        rootValue: root,
        contextValue: { env },
        variableValues: body.variables,
        operationName: body.operationName,
    });
    if (result.errors) console.log('graphql errors:', result.errors.map((e) => e.message).join(' | '));
    return Response.json(result);
}
