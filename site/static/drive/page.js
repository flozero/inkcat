// Google renvoie ici après le choix des fichiers (il refuse l'adresse locale d'une liseuse). La réponse repart vers la
// liseuse, dont l'adresse est dans state : « <mot>.<adresse>.<port> ». Rien n'est gardé ni envoyé ailleurs.
// Seulement vers une adresse d'un réseau privé : ce lien ne peut mener à aucun autre site.
const query = new URLSearchParams(location.search);
const found = /^([\w-]{8,40})\.((\d{1,3})\.(\d{1,3})\.\d{1,3}\.\d{1,3})\.(80|8080)$/.exec(query.get("state") || "");
if (found) {
    const [, , address, a, b, port] = found;
    const local = a === "10" || (a === "192" && b === "168") || (a === "172" && b >= 16 && b <= 31) || (a === "100" && b >= 64 && b <= 127);
    if (local) {
        const answer = new URLSearchParams({ state: query.get("state") });
        for (const key of ["code", "error"]) if (query.has(key)) answer.set(key, query.get(key));
        const target = `http://${address}${port === "80" ? "" : `:${port}`}/google?${answer}`;
        history.replaceState(null, "", "/drive/"); // le code ne reste pas dans l'historique
        document.getElementById("text").textContent = "If nothing happens, check that the phone is on the same Wi-Fi as the eReader, then touch the button.";
        const send = document.getElementById("send");
        send.textContent = "Send to the eReader";
        send.href = target;
        location.href = target;
    }
}
