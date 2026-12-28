// Les versions publiées, à côté du site (site/build.py) : la liste, puis un paquet téléchargé, vérifié et ouvert.
const KEY = "{{key}}"; // la clé publique des mises à jour, celle de apps/update/key.h

export async function listReleases() {
  const response = await fetch("/releases/list.json", { cache: "no-store" });
  if (!response.ok) throw new Error("Cannot get the list of versions. Check your internet connection.");
  return response.json();
}

async function read(url, progress) {
  const response = await fetch(url);
  if (!response.ok) throw new Error(`${url}: ${response.status}`);
  const size = Number(response.headers.get("Content-Length"));
  const parts = [];
  let done = 0;
  for await (const part of response.body) {
    parts.push(part);
    done += part.length;
    if (size) progress(Math.min(done / size, 1));
  }
  return new Uint8Array(await new Blob(parts).arrayBuffer());
}

const bytes = (base64) => Uint8Array.from(atob(base64.trim()), (c) => c.charCodeAt(0));

// openssl signe en DER (deux nombres précédés de leur taille) ; le navigateur veut les deux nombres, sur 32 octets chacun.
function rawSignature(der) {
  const raw = new Uint8Array(64);
  let at = 2;
  for (const end of [32, 64]) {
    const size = der[at + 1];
    const number = der.slice(at + 2, at + 2 + size).slice(-32);
    raw.set(number, end - number.length);
    at += 2 + size;
  }
  return raw;
}

async function signed(data, signature) {
  const curve = { name: "ECDSA", namedCurve: "P-256" };
  const key = await crypto.subtle.importKey("spki", bytes(KEY), curve, false, ["verify"]);
  return crypto.subtle.verify({ name: "ECDSA", hash: "SHA-256" }, key, rawSignature(bytes(signature)), data);
}

// Un zip : la liste des fichiers est à la fin.
async function unzip(data) {
  const view = new DataView(data.buffer);
  let end = data.length - 22;
  while (end >= 0 && view.getUint32(end, true) !== 0x06054b50) end--;
  if (end < 0) throw new Error("not a zip");
  const files = new Map();
  let at = view.getUint32(end + 16, true);
  for (let left = view.getUint16(end + 10, true); left > 0; left--) {
    const method = view.getUint16(at + 10, true);
    const packed = view.getUint32(at + 20, true);
    const size = view.getUint32(at + 24, true);
    const nameSize = view.getUint16(at + 28, true);
    const name = new TextDecoder().decode(data.subarray(at + 46, at + 46 + nameSize));
    const local = view.getUint32(at + 42, true);
    const start = local + 30 + view.getUint16(local + 26, true) + view.getUint16(local + 28, true);
    let content = new Blob([data.subarray(start, start + packed)]);
    if (method === 8) content = await new Response(content.stream().pipeThrough(new DecompressionStream("deflate-raw"))).blob();
    if (content.size !== size) throw new Error(`${name}: wrong size`);
    files.set(name, content);
    at += 46 + nameSize + view.getUint16(at + 30, true) + view.getUint16(at + 32, true);
  }
  return files;
}

const under = (files, folder) => new Map([...files].filter(([name]) => name.startsWith(folder)).map(([name, content]) => [name.slice(folder.length), content]));

export async function download(release, progress) {
  let data, signature;
  try {
    signature = new TextDecoder().decode(await read(`/releases/${release.file}.sig`, () => {}));
    data = await read(`/releases/${release.file}`, progress);
  } catch (error) {
    console.error(error);
    throw new Error("The download did not finish. Check your internet connection and try again.");
  }
  const bad = "This version is damaged, or not made by Inkcat. Nothing was changed.";
  if (!(await signed(data, signature).catch(() => false))) throw new Error(bad);
  const files = await unzip(data).catch(() => { throw new Error(bad); });
  const found = { version: under(files, "version/"), base: under(files, "base/"), koboRoot: files.get("KoboRoot.tgz") };
  // La version demandée, pas une autre, plus vieille, qu'on ferait passer pour elle.
  const info = files.has("info.json") ? JSON.parse(await files.get("info.json").text()) : {};
  const complete = found.version.size && found.base.has("boot.sh") && found.koboRoot;
  if (info.version !== release.version || !complete) throw new Error(bad);
  return found;
}
