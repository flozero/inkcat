// Rend les fichiers de public/ (release, files/<sha256>) ; appelé par le serveur (src/index.js, /update/).
export default {
    fetch: (request, env) => env.ASSETS.fetch(request),
};
