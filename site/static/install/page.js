// La page montre une seule partie à la fois : choisir la Kobo, installer, puis l'éjecter.
import { Kobo, explain } from "./kobo.js";
import { download, listReleases } from "./package.js";

const find = (selector) => document.querySelector(selector);
let kobo = null;
let state = null;
let releases = [];

const EJECT = "Eject the Kobo in the file manager of this computer. Only then, unplug it.";
const SETTLE = 50; // secondes : un ordinateur garde jusqu'à 45 s ce qu'il a à écrire, et une page ne peut pas le presser
const SSH_STEP = "SSH opens with your password. The IP address of the Kobo is in Settings. From a computer on the same Wi-Fi: ssh root@ADDRESS.";
const FINISHED = {
  install: ["Now, eject the Kobo", [EJECT, "It restarts on its own, a few times. Wait two minutes.", "If it does not restart, hold the power button, turn it off, then on again."],
    "If Inkcat does not start, the Kobo goes back to its own interface. Connect it here again to see why."],
  kobo: ["Now, eject the Kobo", [EJECT, "Restart it: it starts on Kobo's interface."], "To come back to Inkcat, connect it here again."],
  inkcat: ["Now, eject the Kobo", [EJECT, "Restart it: it starts on Inkcat."], ""],
  "ssh-on": ["SSH opens at the next start", [EJECT, "Restart it.", SSH_STEP], "Do this at home, not on a public Wi-Fi."],
  "ssh-off": ["SSH closes at the next start", [EJECT, "Restart it."], ""],
  remove: ["Inkcat is removed", [EJECT, "Restart it: it starts on Kobo's interface."], "Your progress and your notes are kept on the Kobo, in case you come back."],
};

function show(part) {
  for (const section of document.querySelectorAll("main > section")) section.hidden = section.id !== part;
}

// « 2026-12-20.1534-abc1234 » : la date suffit, l'heure en plus si deux versions sont du même jour.
function versionName(version) {
  const [, dev, day, hour, minute] = version.match(/^(dev-)?(\d{4}-\d\d-\d\d)\.(\d\d)(\d\d)/) || [];
  if (!day) return version;
  const date = new Date(`${day}T00:00:00Z`).toLocaleDateString("en-GB", { day: "numeric", month: "long", year: "numeric", timeZone: "UTC" });
  const twice = releases.filter((r) => r.version.includes(day)).length > 1;
  return date + (twice ? `, ${hour}:${minute}` : "") + (dev ? " (test)" : "");
}

function showReady() {
  let now = "It runs Kobo's own interface.";
  if (state.inkcat) now = `Inkcat is on it: version of ${versionName(state.inkcat)}.`;
  if (state.koboFirst) now += " It starts on Kobo's interface.";
  if (state.pending) now = "Inkcat is copied. Eject the Kobo and restart it to finish.";
  find("#now").textContent = now;
  find("#trouble").hidden = !state.trouble;
  find("#trouble").textContent = `The last installation did not work: ${state.trouble}. The Kobo went back to its own interface.`;
  find("#before").hidden = state.inkcat;
  find("#with-ssh").hidden = state.inkcat;
  const ssh = find("#ssh"); // au départ, comme sur la Kobo : décocher le ferme
  if (ssh.dataset.kobo !== String(state.ssh)) {
    ssh.dataset.kobo = state.ssh;
    ssh.checked = state.ssh;
  }
  find("#more").hidden = !state.inkcat;
  find("#row-kobo").hidden = state.koboFirst;
  find("#row-inkcat").hidden = !state.koboFirst;
  find("#row-ssh-on").hidden = state.ssh;
  find("#row-ssh-off").hidden = !state.ssh;
  showChoice();
  show("ready");
}

function showChoice() {
  const chosen = releases[find("#version").selectedIndex];
  find("#choose").hidden = !chosen;
  if (!chosen) return;
  find("#notes").textContent = chosen.notes;
  const button = find("#install");
  button.textContent = !state.inkcat ? "Install Inkcat" : chosen.version === state.inkcat ? "Install again" : "Install this version";
  find("#ssh-secret").hidden = !withSSH();
  button.disabled = !state.inkcat && !find("#agree").checked || withSSH() && !good("#ssh-password");
  find('[data-action="ssh-on"]').disabled = !good("#ssh-new");
}

// Relit la Kobo : elle a pu être débranchée.
async function refresh() {
  try {
    state = await kobo.state();
  } catch (error) {
    console.error(error);
    kobo = null;
    return show("connect");
  }
  if (!state) return show("wrong");
  if (!state.supported) return show("unsupported");
  try {
    releases = await listReleases();
    find("#problem").textContent = "No version is published yet.";
  } catch (error) {
    find("#problem").textContent = error.message;
  }
  find("#problem").hidden = releases.length > 0;
  find("#version").replaceChildren(...releases.map((r, i) => new Option(versionName(r.version) + (r.beta ? " (beta)" : i === 0 ? " (latest)" : ""), r.version)));
  showReady();
}

async function choose() {
  let folder;
  try {
    folder = await window.showDirectoryPicker({ id: "kobo", mode: "readwrite" });
  } catch (error) {
    if (error.name !== "AbortError") console.error(error);
    return; // fermé sans choisir, ou refusé
  }
  kobo = new Kobo(folder);
  await refresh();
}

function progress(text, percent) {
  find("#step").textContent = text;
  find("#bar").value = percent;
}

async function settle() {
  for (let i = 0; i < SETTLE; i++) {
    progress("The computer is still writing. Do not unplug the Kobo.", 95 + i * 5 / SETTLE);
    await new Promise((done) => setTimeout(done, 1000));
  }
}

const good = (field) => find(field).value.length >= 8; // un mot de passe assez long
const withSSH = () => !state.inkcat && !state.ssh && find("#ssh").checked; // le SSH va s'ouvrir

const actions = {
  async install() {
    const files = await download(releases[find("#version").selectedIndex], (part) => progress("Downloading…", part * 40));
    await kobo.install(files, (part) => progress("Copying to the Kobo…", 40 + part * 55));
    if (!find("#with-ssh").hidden) await kobo.useSSH(find("#ssh").checked, withSSH() ? find("#ssh-password").value : "");
  },
  kobo: () => kobo.useKobo(),
  inkcat: () => kobo.useInkcat(),
  "ssh-on": () => kobo.useSSH(true, find("#ssh-new").value),
  "ssh-off": () => kobo.useSSH(false),
  remove: () => kobo.uninstall(),
};

const stay = (event) => event.preventDefault(); // « Quitter la page ? » pendant la copie

async function run(action) {
  progress("Working…", 0);
  show("working");
  window.addEventListener("beforeunload", stay);
  try {
    await actions[action]();
    await settle();
    const [title, texts, more] = FINISHED[action];
    const steps = action === "install" && withSSH() ? [...texts, SSH_STEP] : texts;
    find("#restart").hidden = action !== "install";
    find("#done h1").textContent = title;
    find("#done ol").replaceChildren(...steps.map((text) => Object.assign(document.createElement("li"), { textContent: text })));
    find("#done .small").textContent = more;
    show("done");
  } catch (error) {
    find("#error p").textContent = explain(error);
    show("error");
  }
  window.removeEventListener("beforeunload", stay);
}

for (const button of document.querySelectorAll(".pick")) button.onclick = choose;
for (const button of document.querySelectorAll(".back")) button.onclick = refresh;
for (const button of document.querySelectorAll("[data-action]")) button.onclick = () => run(button.dataset.action);
find("#version").onchange = find("#agree").onchange = find("#ssh").onchange = showChoice;
find("#ssh-password").oninput = find("#ssh-new").oninput = showChoice;
// Enlever : un deuxième appui, dans les 5 secondes.
find("#remove").onclick = ({ target }) => {
  if (target.dataset.sure) return run("remove");
  target.dataset.sure = "1";
  target.textContent = "Remove, sure?";
  setTimeout(() => { delete target.dataset.sure; target.textContent = "Remove"; }, 5000);
};
// Le guide de cet ordinateur, à l'onglet de l'app.
const system = /Mac/.test(navigator.userAgent) ? "mac/" : /Linux/.test(navigator.userAgent) ? "linux/" : "";
for (const link of document.querySelectorAll(".app")) link.href = `/docs/install/${system}#with-the-app`;
show(window.showDirectoryPicker ? "connect" : "browser");
