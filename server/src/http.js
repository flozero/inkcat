// Les appels aux sites des sources : un User-Agent générique, et un cache (Cache API) pour
// ne pas redemander la même chose trop souvent.

export const USER_AGENT = 'kobo-os/1.0';

// Un GET (ou un POST si form est donné) qui rend le texte de la réponse. ttl (en secondes) :
// garde la réponse ce temps-là dans le cache ; throttle : une fonction attendue avant d'aller
// sur le réseau (pas pour une réponse du cache).
export async function getText(url, { ttl = 0, headers = {}, throttle, label = 'source', form } = {}) {
    const body = form ? new URLSearchParams(form).toString() : null;
    // Le cache ne garde que des GET : un POST y est rangé sous l'adresse suivie de son corps.
    const key = body ? `${url}?${body}` : url;
    const cache = ttl > 0 && typeof caches !== 'undefined' ? caches.default : null;
    if (cache) {
        const hit = await cache.match(key);
        if (hit) return hit.text();
    }
    if (throttle) await throttle();
    const response = await fetch(url, {
        method: body ? 'POST' : 'GET',
        body,
        headers: {
            'User-Agent': USER_AGENT,
            ...(body && { 'Content-Type': 'application/x-www-form-urlencoded' }),
            ...headers,
        },
    });
    if (!response.ok) {
        if (response.status === 429) throw new Error(`${label}: too many requests, try again in a minute`);
        if (response.status === 404) throw new Error(`${label}: not found`);
        throw new Error(`${label}: error ${response.status}`);
    }
    const text = await response.text();
    if (cache) {
        const stored = new Response(text, { headers: { 'Cache-Control': `public, max-age=${ttl}` } });
        await cache.put(key, stored);
    }
    return text;
}

// Pareil, pour une réponse en JSON.
export async function getJson(url, options = {}) {
    const headers = { Accept: 'application/json', ...options.headers };
    return JSON.parse(await getText(url, { ...options, headers }));
}

// Une file d'attente : au plus un appel tous les gap ms (pour les limites d'un site).
// Elle vaut pour une instance du Worker : assez pour un seul lecteur.
export function spacing(gap) {
    let next = 0;
    return async () => {
        const now = Date.now();
        const at = Math.max(now, next);
        next = at + gap;
        if (at > now) await new Promise((resolve) => setTimeout(resolve, at - now));
    };
}
