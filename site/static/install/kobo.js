// La Kobo branchée en USB : le dossier que l'utilisateur a choisi. Lire son état, installer, enlever.
const INKCAT = ".adds/kobo-os/";
const WRITE = "Cannot write on the Kobo. Is it still connected, with enough space?";
const BUSY = "The Kobo has not finished its last update. Eject it, restart it, wait two minutes, then try again.";

// .kobo/version : « numéro de série,…,firmware,…,modèle ». Le numéro de série commence par N428 (N428B aussi) et le
// modèle finit par 390 : une Libra Colour. Les deux, pour ne jamais toucher à une autre liseuse.
const LIBRA_COLOUR = /^N428[^,]*,.*,0{8}-0{4}-0{4}-0{4}-0{9}390$/;

const missing = (error) => ["NotFoundError", "TypeMismatchError"].includes(error.name);

export class Kobo {
  constructor(folder) { this.folder = folder; }

  // Le dossier d'un chemin, et le nom au bout.
  async place(path, create = false) {
    const names = path.split("/").filter(Boolean);
    const name = names.pop();
    let folder = this.folder;
    for (const part of names) folder = await folder.getDirectoryHandle(part, { create });
    return { folder, name };
  }

  // Le contenu d'un fichier, null s'il n'existe pas.
  async read(path) {
    try {
      const { folder, name } = await this.place(path);
      return await (await (await folder.getFileHandle(name)).getFile()).text();
    } catch (error) {
      if (missing(error)) return null;
      throw error;
    }
  }

  async has(path) { return (await this.read(path)) !== null; }

  // Le navigateur écrit à côté, puis renomme (close) : jamais un fichier à moitié.
  async write(path, content = "") {
    const { folder, name } = await this.place(path, true);
    const file = await (await folder.getFileHandle(name, { create: true })).createWritable();
    await file.write(content);
    await file.close();
  }

  // Le même fichier est déjà là : ne pas le réécrire, une coupure pourrait le vider.
  async same(path, content) {
    try {
      const { folder, name } = await this.place(path);
      const here = new Uint8Array(await (await (await folder.getFileHandle(name)).getFile()).arrayBuffer());
      const wanted = new Uint8Array(await new Blob([content]).arrayBuffer());
      return here.length === wanted.length && here.every((byte, i) => byte === wanted[i]);
    } catch (error) {
      if (missing(error)) return false;
      throw error;
    }
  }

  async remove(...paths) {
    for (const path of paths) {
      try {
        const { folder, name } = await this.place(path);
        await folder.removeEntry(name, { recursive: true });
      } catch (error) {
        if (!missing(error)) throw error;
      }
    }
  }

  // Ce qu'il y a dessus ; null si ce dossier n'est pas une Kobo.
  async state() {
    const version = await this.read(".kobo/version");
    if (version === null) return null;
    const inkcat = await this.has(`${INKCAT}boot.sh`) ? (await this.read(`${INKCAT}version`) || "").trim() : "";
    return {
      supported: LIBRA_COLOUR.test(version.split("\n")[0].trim()),
      inkcat, // la version de Inkcat dessus ("" sans)
      koboFirst: inkcat !== "" && await this.has(`${INKCAT}use-nickel`), // là, mais la liseuse démarre sur l'interface de Kobo
      pending: await this.has(`${INKCAT}installing`) || await this.has(`${INKCAT}update/install-next`), // copié, pas encore redémarrée
      ssh: await this.has(".kobo/ssh-enabled"),
      trouble: await this.trouble(),
    };
  }

  // La fin d'install.log (installer/reader/install.sh), si elle dit un échec ; sinon le retour automatique à
  // l'interface de Kobo (boot.sh).
  async trouble() {
    const last = async (path) => (await this.read(INKCAT + path) || "").trim().split("\n").pop();
    const [, why] = (await last("install.log")).split("stopped: ");
    if (why) return why;
    const back = (await last("update/log")).endsWith("retour à l'interface de Kobo");
    return back && await this.has(`${INKCAT}use-nickel`) ? "the home screen did not start" : "";
  }

  // Copie une version. L'ordre compte : débranchée à n'importe quel moment, la Kobo démarre toujours, sur ce qu'elle
  // avait avant.
  //   - Inkcat n'y est pas (ou n'a pas marché, ou son boot.sh n'est pas entier) : tout, puis boot.sh (sans lui, le rcS changé lance l'interface de Kobo),
  //     puis KoboRoot.tgz ;
  //   - Inkcat y est : comme une mise à jour, dans update/next ; boot.sh la mettra en place, et garde celle d'avant.
  async install({ version, base, koboRoot }, progress) {
    const present = (await this.read(`${INKCAT}boot.sh`) || "").includes("\n# fin de boot.sh") && await this.has(`${INKCAT}start.sh`) && !(await this.trouble());
    for (const name of ["trial", "undo", "failed", "install-next", "install-previous"]) {
      if (present && await this.has(`${INKCAT}update/${name}`)) throw new Error(BUSY);
    }
    if (present) await this.remove(`${INKCAT}update/ready`, `${INKCAT}update/release`, `${INKCAT}update/next`);
    else await this.remove(`${INKCAT}boot.sh`, `${INKCAT}update`);
    const folder = present ? `${INKCAT}update/next/` : INKCAT;
    let done = 0;
    for (const [name, content] of version) {
      await this.write(folder + name, content);
      progress(++done / version.size);
    }
    await this.remove(`${INKCAT}install.log`, `${INKCAT}use-nickel`);
    await this.write(INKCAT + (present ? "update/install-next" : "first-boot"));
    for (const [name, content] of [...base].filter(([name]) => name !== "boot.sh").concat([["boot.sh", base.get("boot.sh")]])) {
      if (!(await this.same(INKCAT + name, content))) await this.write(INKCAT + name, content);
    }
    await this.write(`${INKCAT}installing`);
    await this.write(".kobo/KoboRoot.tgz", koboRoot);
  }

  // La liseuse démarre sur l'interface de Kobo, jusqu'à useInkcat.
  useKobo() { return this.write(`${INKCAT}use-nickel`); }
  useInkcat() { return this.remove(`${INKCAT}use-nickel`); }

  // Le SSH de Kobo (/etc/init.d/ssh) : il s'ouvre au démarrage si .kobo/ssh-enabled est là. Le mot de passe, dans
  // .kobo/ssh-password, est mis puis effacé au démarrage (tools/boot/start.sh). Fermé, il est oublié.
  async useSSH(on, password = "") {
    if (on && password) await this.write(".kobo/ssh-password", `${password}\n`);
    if (!on) await this.remove(".kobo/ssh-password");
    await this.write(`.kobo/ssh-${on ? "enabled" : "disabled"}`);
    await this.remove(`.kobo/ssh-${on ? "disabled" : "enabled"}`);
  }

  // Enlève Inkcat : boot.sh d'abord, sans lui le rcS changé lance l'interface de Kobo et laisse ses mises à jour
  // s'installer. data/ reste : la progression, les notes, les réglages.
  async uninstall() {
    if (await this.has(`${INKCAT}installing`)) await this.remove(".kobo/KoboRoot.tgz"); // copié, pas encore installé
    await this.remove(".kobo/ssh-password", `${INKCAT}boot.sh`);
    const { folder, name } = await this.place(INKCAT);
    const names = [];
    for await (const entry of (await folder.getDirectoryHandle(name)).keys()) names.push(entry);
    for (const entry of names) if (entry.toLowerCase() !== "data") await this.remove(INKCAT + entry);
  }
}

// L'erreur à montrer : la nôtre telle quelle, celle du navigateur (débranchée, pleine) en mots simples.
export function explain(error) {
  console.error(error);
  return error instanceof DOMException || error instanceof TypeError ? WRITE : error.message;
}
