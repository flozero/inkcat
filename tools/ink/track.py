"""track.py sortie.pkl : les tables du suivi de Best (lib/display.c), depuis le modèle appris à la caméra (track.npz).
Écrit lib/waveform_track.c, TRACK_REST (lib/waveform.h), et les séquences pour export.py : le code d'un point y est sa poussée.

Le modèle : un point a une teinte x (0 à 15) et une mémoire y ; une poussée de d trames (-12 à 12) le mène à step(x, y, d). Appris sur
de vraies suites de gris de webtoon, trois points voisins à la fois (comme une couleur du filtre), à 29 °C."""
import pathlib, pickle, re, sys
import numpy as np

HERE = pathlib.Path(__file__).parent
LIB = HERE.parents[1] / "lib"
FRAMES, TONES, MEMORIES, FIRST, STEP = 12, 120, 24, -1.0, 0.15
model = np.load(HERE / "track.npz")
weights = [model[f"p{k}"] for k in range(6)]
TONE = model["tone"]  # les 16 gris de GC16
lowest, memory_step = float(model["lowest"]), float(model["memory_step"])


def step(x, y, d):
    seen = np.stack([(x - 7.5) / 8, y, d / 8, abs(d) / 8, (d == 0) * 1.0, (d > 0) * 1.0], -1)
    a = np.tanh(seen @ weights[0] + weights[3])
    b = np.tanh(a @ weights[1] + weights[4])
    out = b @ weights[2] + weights[5]
    return x + 8 * out[..., 0], 0.7 * y + out[..., 1]


def sequence(push):
    """Les trames d'une poussée, réparties sur toute la durée."""
    frames = ["."] * FRAMES
    for k in range(abs(push)):
        frames[min(FRAMES - 1, int((k + 0.5) * FRAMES / abs(push)))] = "W" if push > 0 else "B"
    return "".join(frames)


def push_of(code, target):
    """Comme push_of (lib/display.c)."""
    if 1 <= code <= 25 and code != target: return code - 13
    return target - 13 if code == 27 and 1 <= target <= 25 else 0


def c_table(values):
    if np.ndim(values) == 0: return str(int(values))
    return "{" + ",".join(c_table(v) for v in values) + "}"


def c_rows(name, sizes, table):
    rows = ["    {" + ",\n     ".join(c_table(v) for v in tone) + "}," for tone in table]
    return [f"const uint8_t {name}{sizes} = {{"] + rows + ["};", ""]


x, y, d = np.meshgrid(FIRST + STEP * np.arange(TONES), lowest + memory_step * np.arange(MEMORIES), np.arange(-FRAMES, FRAMES + 1.0), indexing="ij")
tone, memory = step(x, y, d)
following = np.stack([np.clip(np.round((tone - FIRST) / STEP), 0, TONES - 1), np.clip(np.round((memory - lowest) / memory_step), 0, MEMORIES - 1)], -1)

# Pour chaque gris voulu : la poussée qui arrive juste avant lui, et la part des points qui en prennent une de plus.
reached = np.maximum.accumulate(tone, 2)
pick = np.zeros((TONES, MEMORIES, 16, 2), int)
for grey in range(1, 15):
    k = np.clip((reached <= TONE[grey]).sum(2) - 1, 0, 2 * FRAMES - 1)[..., None]
    before, after = np.take_along_axis(reached, k, 2)[..., 0], np.take_along_axis(reached, k + 1, 2)[..., 0]
    pick[:, :, grey, 0] = k[..., 0]
    pick[:, :, grey, 1] = np.round(64 * np.clip((TONE[grey] - before) / np.maximum(after - before, 1e-6), 0, 1))
# Vers le blanc : assez pour y être, une de plus, et deux encore au choix de la charge. Vers le noir : 9 ou 12 (display.c).
arrived = tone[:, :, FRAMES + 4 :] >= TONE[15] - 0.2
need = np.where(arrived.any(2), arrived.argmax(2) + 4, FRAMES)
pick[:, :, 15, 0] = np.minimum(need + 1, FRAMES - 2) + FRAMES
pick[:, :, (0, 15), 1] = 32

rest = round(-lowest / memory_step)
lines = ["// Écrit par tools/ink/track.py : le suivi de chaque point en Best (lib/display.c), appris à la caméra. track_next : la",
         "// teinte (par 0,15 niveau, depuis -1) et la mémoire d'un point après chaque poussée (-12 à 12 trames). track_pick : pour",
         "// chaque gris voulu, la poussée (+ 12), et la part des points (sur 64) qui en prennent une de plus. track_pull : la part de",
         "// la poussée des voisins qu'un point reçoit (sur 64), par gris d'avant, quand ils vont plus vers le noir que lui, ou le blanc.",
         '#include "waveform.h"', "", f"const uint8_t track_tone[16] = {c_table(np.round((TONE - FIRST) / STEP))};", ""]
lines += c_rows("track_next", "[TRACK_TONES][TRACK_MEMORIES][25][2]", following)
lines += c_rows("track_pick", "[TRACK_TONES][TRACK_MEMORIES][16][2]", pick)
lines.append(f"const uint8_t track_pull[2][16] = {c_table(np.round(64 * model['p7']))[:]}, {c_table(np.round(64 * model['p6']))}".replace("= {", "= {{", 1) + "};")
(LIB / "waveform_track.c").write_text("\n".join(lines) + "\n")
header = LIB / "waveform.h"
header.write_text(re.sub(r"#define TRACK_REST \d+", f"#define TRACK_REST {rest}", header.read_text()))

codes = {(old, new): (sequence(push_of(2 * old, 2 * new)), sequence(push_of(2 * old + 1, 2 * new)), 0) for old in range(16) for new in range(16)}
pickle.dump(codes, open(sys.argv[1], "wb"))
