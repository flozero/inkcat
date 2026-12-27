// Les sources du serveur. Ajouter une source : un fichier dans ce dossier (voir mangadex.js
// et le README, « Adding a source »), puis une ligne ici.
//
// Une source (comme une extension Tachiyomi) :
//   id             chaîne de chiffres, unique et qui ne change jamais (les séries y sont rattachées)
//   name, lang     « MangaDex », « fr » ; nsfw : true si elle a des séries pour adultes
//   supportsLatest true si latest() existe
//   popular(page), latest(page), search(query, page)   page à partir de 1
//       → { mangas: [{ key, title, thumbnail, genre: [] }], hasNextPage }
//   genre?(name, page, { latest, query })   les séries d'un genre (« Action »), même réponse ; latest et
//       query (une recherche dedans) facultatifs. La source apparaît alors dans Discover, sur le Kobo
//   manga(key)     → { title, thumbnail, description, genre: [] }
//   chapters(key)  → [{ key, name, number }] du premier au dernier (number : -1 si inconnu)
//   pages(chapterKey) → [{ url, headers? }] les images, dans l'ordre
//   pagesTtl       secondes pendant lesquelles les adresses des pages restent bonnes (défaut 600)
//   report?(url, ok, bytes, ms, cached)   appelé après chaque image (pour les statistiques d'un site)
// Les clés (key) sont celles du site ; le serveur leur donne des identifiants entiers (D1).

import mangadex from './mangadex.js';
import extra from './extra.js';

export const sources = [
    mangadex,
    extra,
].flat();

export function findSource(id) {
    return sources.find((s) => s.id === String(id));
}
