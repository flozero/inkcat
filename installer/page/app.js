// La page demande son état au programme chaque seconde, et montre une seule partie à la fois.
const token = location.hash.slice(1);
const find = (selector) => document.querySelector(selector);
const show = (selector, visible) => { find(selector).hidden = !visible; };
let state = null;
let silent = 0;

// « 2026-12-20.1534-abc1234 » : la date suffit, l'heure en plus si deux versions sont du même jour.
function versionName(version, releases) {
  const [, dev, day, hour, minute] = version.match(/^(dev-)?(\d{4}-\d\d-\d\d)\.(\d\d)(\d\d)/) || [];
  if (!day) return version;
  const date = new Date(`${day}T00:00:00Z`).toLocaleDateString("en-GB", { day: "numeric", month: "long", year: "numeric", timeZone: "UTC" });
  const twice = releases.filter((r) => r.version.includes(day)).length > 1;
  return date + (twice ? `, ${hour}:${minute}` : "") + (dev ? " (test)" : "");
}

const ejected = "Eject the Kobo from this computer, then unplug it.";
const finished = {
  install: ["Now, eject the Kobo", [ejected, "It restarts on its own, a few times. Wait two minutes.", "If it does not restart, hold the power button, turn it off, then on again."],
    "If Inkcat does not start, the Kobo goes back to its own interface. Connect it here again to see why."],
  kobo: ["Now, eject the Kobo", [ejected, "Restart it: it starts on Kobo's interface."], "To come back to Inkcat, connect it here again."],
  inkcat: ["Now, eject the Kobo", [ejected, "Restart it: it starts on Inkcat."], ""],
  "ssh-on": ["SSH opens at the next start", [ejected, "Restart it. Its IP address is in Settings.", "Right away, from a computer on the same Wi-Fi: ssh root@ADDRESS. It asks for a new password."],
    "Until you choose the password, anyone on your Wi-Fi can connect. Do this at home, not on a public Wi-Fi."],
  "ssh-off": ["SSH closes at the next start", [ejected, "Restart it."], ""],
  remove: ["Inkcat is removed", [ejected, "Restart it: it starts on Kobo's interface."], "Your progress and your notes are kept on the Kobo, in case you come back."],
};

function current(s) {
  if (!s) return "closed";
  if (s.job.running) return "working";
  if (s.job.error) return "error";
  if (s.job.done) return "done";
  if (!s.reader) return "connect";
  return s.reader.supported ? "ready" : "unsupported";
}

function showReady(s) {
  const { reader, releases } = s;
  const list = releases || [];
  let now = "It runs Kobo's own interface.";
  if (reader.inkcat) now = `Inkcat is on it: version of ${versionName(reader.inkcat, list)}.`;
  if (reader.koboFirst) now += " It starts on Kobo's interface.";
  if (reader.pending) now = "Inkcat is copied. Eject the Kobo and restart it to finish.";
  find("#now").textContent = now;
  show("#trouble", reader.trouble);
  find("#trouble").textContent = `The last installation did not work: ${reader.trouble}. The Kobo went back to its own interface.`;

  const select = find("#version");
  const names = list.map((r) => r.version).join();
  if (select.dataset.names !== names) {
    select.dataset.names = names;
    select.replaceChildren(...list.map((r, i) => new Option(versionName(r.version, list) + (i === 0 ? " (latest)" : ""), r.version)));
  }
  const chosen = list.find((r) => r.version === select.value);
  find("#notes").textContent = chosen ? chosen.notes : "";
  show("#choose", list.length > 0);
  show("#before", !reader.inkcat);
  const button = find("#install");
  button.textContent = !reader.inkcat ? "Install Inkcat" : select.value === reader.inkcat ? "Install again" : "Install this version";
  button.disabled = !reader.inkcat && !find("#agree").checked;
  show("#problem", s.problem);
  find("#problem span").textContent = `${s.problem}.`;
  show("#more", reader.inkcat);
  show("#row-kobo", !reader.koboFirst);
  show("#row-inkcat", reader.koboFirst);
  show("#row-ssh-on", !reader.ssh);
  show("#row-ssh-off", reader.ssh);
}

function render() {
  const part = current(state);
  for (const section of document.querySelectorAll("section")) section.hidden = section.id !== part;
  if (part === "ready") showReady(state);
  if (part === "working") {
    find("#step").textContent = state.job.text;
    find("#bar").value = state.job.percent;
  }
  if (part === "error") find("#error p").textContent = `${state.job.error}.`;
  if (part === "done") {
    const [title, steps, more] = finished[state.job.done];
    find("#done h1").textContent = title;
    find("#done ol").replaceChildren(...steps.map((text) => Object.assign(document.createElement("li"), { textContent: text })));
    find("#done .small").textContent = more;
  }
}

async function refresh() {
  try {
    const response = await fetch("api/state", { headers: { "X-Token": token } });
    if (!response.ok) throw new Error(response.status);
    const text = await response.text();
    silent = 0;
    if (text === refresh.last) return;
    refresh.last = text;
    state = JSON.parse(text);
  } catch {
    if (++silent < 3) return;
    state = refresh.last = null;
  }
  render();
}

async function run(action, version) {
  const body = JSON.stringify({ action, version, path: state.reader ? state.reader.path : "" });
  const response = await fetch("api/run", { method: "POST", headers: { "X-Token": token }, body });
  if (!response.ok) alertLine(await response.text());
  refresh();
}

function alertLine(text) {
  state = { job: { error: text.trim() } };
  refresh.last = null;
  render();
}

find("#version").onchange = find("#agree").onchange = render;
find("#install").onclick = () => run("install", find("#version").value);
find("#reload").onclick = () => run("reload");
for (const button of document.querySelectorAll("[data-action]")) button.onclick = () => run(button.dataset.action);
for (const button of document.querySelectorAll(".clear")) button.onclick = () => run("clear");
// Enlever : un deuxième appui, dans les 5 secondes.
find("#remove").onclick = ({ target }) => {
  if (target.dataset.sure) return run("remove");
  target.dataset.sure = "1";
  target.textContent = "Remove, sure?";
  setTimeout(() => { delete target.dataset.sure; target.textContent = "Remove"; }, 5000);
};
refresh();
setInterval(refresh, 1000);
