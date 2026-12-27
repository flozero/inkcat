"""Synchroniser les séquences : sync.py table.pkl trames sync.pkl [known.pkl, de tune.py] (à donner à export.py). Si, pour chaque couple de gris, la moyenne des
points (part f par le blanc) suit le même chemin ancien + (nouveau - ancien) * g(t), un carré de n'importe quelle image
passe de l'ancien ton au nouveau sans rien dépasser. On choisit la poussée et la fin (parmi celles qui arrivent au bon gris
d'après la table : un point noir ou blanc peut aller droit au gris, sans repasser par un bord), où mettre les trames
vides, et la part f."""
import os, sys, pickle, itertools
from multiprocessing import Pool
from simulate import *

def spread(s, idle):
    """s avec idle trames vides réparties entre ses trames."""
    k = len(s) - 1
    if k < 1: return s + "." * idle
    cut = [round(idle * i / k) for i in range(k + 1)]
    return "".join(c + "." * (cut[i + 1] - cut[i] if i < k else 0) for i, c in enumerate(s))

KEEP = 12 # les séquences essayées par couple et par bord
CHARGE = float(os.environ.get("CHARGE", 0.1)) # ce que coûte la charge (drift.py dit si elle reste bornée)
LAND = 60 # ce que coûte une erreur d'arrivée d'un niveau
def sequences(t, old, side, new):
    """(poussée, fin, l'erreur d'arrivée attendue, ce que coûte la charge), les meilleures d'abord."""
    if new in (0, 15): return [(t.sequence(old, side, new), "", 0.0, 0.0)]
    seen = [(s.replace(".", ""), v) for (o, d, n, s), v in t.known.items() if (o, d, n) == (old, side, new)]
    out, gaps = [], []
    for (s, tail) in t.tails:
        if s != side or not tail: continue
        for n in range(14):
            if n + len(tail) > 14 or (n < 4 and old != 15 * side): continue # trop court : garde l'ancien gris
            miss = t.lands(old, side, new, n, tail) - t.tone[new] - t.aim(old, new)
            gaps += [(total - count * miss, count) for q, (total, count) in seen if q == "BW"[side] * n + tail.replace(".", "")]
            out.append(("BW"[side] * n, tail, miss, CHARGE * t.charge(old, side, new, n, tail) ** 2))
    shift = sum(g for g, _ in gaps) / (sum(c for _, c in gaps) + 4) # ce que la table rate, pour ce couple
    out = sorted([(p, q, m + shift, c) for p, q, m, c in out], key=lambda x: LAND * x[2] ** 2 + x[3])
    good = [x for x in out if LAND * x[2] ** 2 + x[3] < LAND * out[0][2] ** 2 + out[0][3] + 12]
    direct = sorted(good, key=lambda x: len(x[0]) + len(x[1]))[:KEEP // 2] # et parmi elles les plus directes
    tested = [x for x in out if any(q == (x[0] + x[1]).replace(".", "") for q, _ in seen)][:KEEP // 2]
    return list(dict.fromkeys(good[:KEEP // 2] + direct + tested))

def candidates(push, tail, frames):
    free, out = frames - len(push) - len(tail), set()
    if free < 0: return []
    for a, b, c, e in itertools.product(range(free + 1), range(0, free + 1, 2), range(3), range(0, free + 1, 2)):
        if a + b + c + e > free or (not tail and (c or e)) or (not push and (b or c)): continue
        out.add("." * a + spread(push, b) + "." * c + spread(tail, e) + "." * (free - a - b - c - e))
    return sorted(out)

def options(job):
    old, side, new, frames, all, known = job
    c, miss, cost = [], [], []
    for push, tail, m, charge in all:
        for s in candidates(push, tail, frames):
            total, count = known.get(s.strip("."), (0.0, 0)) # mesurée : son erreur vraie ; sinon l'attendue, et un doute
            c.append(s); miss.append((total + 2 * m) / (count + 2)); cost.append(charge + (0 if new in (0, 15) else LAND * 0.5 ** 2 / (1 + count)))
    return c, np.array(miss), np.array(cost), np.array([path(old, new, s, frames) for s in c])

def solve(t, frames, weight, grain=0.02, rounds=8):
    jobs = [(o, s, n, frames, sequences(t, o, s, n), {q: v for (a, d, b, q), v in t.known.items() if (a, d, b) == (o, s, n)}) for o in range(16) for n in range(16) if o != n for s in (0, 1)]
    with Pool(8) as pool: found = pool.map(options, jobs, 8)
    all = {(o, n): (found[2 * i], found[2 * i + 1]) for i, (o, n) in enumerate((j[0], j[2]) for j in jobs[::2])}
    g = np.clip((np.arange(frames + 1) - 3) / (frames - 5), 0, 1); chosen = {}
    for _ in range(rounds):
        for (o, n), ((ca, ma, xa, A), (cb, mb, xb, B)) in all.items():
            want = TONE[o] + (TONE[n] - TONE[o]) * g
            if n in (0, 15):
                i = ((A - want) ** 2).sum(1).argmin(); chosen[o, n] = (ca[i], ca[i], 0.5, A[i]); continue
            a, b = A - want, B - want # f*b + (1-f)*a
            aa, bb, ab = (a * a).sum(1)[:, None], (b * b).sum(1)[None], a @ b.T
            d = aa + bb - 2 * ab
            f = np.clip((aa - ab - grain * d / 2) / np.maximum(d * (1 - grain), 1e-6), 0.08, 0.92)
            cost = f * f * bb + (1 - f) ** 2 * aa + 2 * f * (1 - f) * ab + grain * f * (1 - f) * d + (1 - f) * xa[:, None] + f * xb[None] \
                + LAND / 2 * (((1 - f) * ma[:, None] + f * mb[None]) ** 2 + (1 - f) * ma[:, None] ** 2 + f * mb[None] ** 2)
            i, j = np.unravel_index(cost.argmin(), cost.shape)
            chosen[o, n] = (ca[i], cb[j], float(f[i, j]), f[i, j] * B[j] + (1 - f[i, j]) * A[i])
        # le chemin commun le mieux suivi
        top = sum(weight[k] * (TONE[k[1]] - TONE[k[0]]) * (v[3] - TONE[k[0]]) for k, v in chosen.items())
        g = np.maximum.accumulate(np.clip(top / sum(weight[k] * (TONE[k[1]] - TONE[k[0]]) ** 2 for k in chosen), 0, 1))
    return chosen, g

def frequency(all_shots):
    w = np.zeros(256)
    for shots in all_shots:
        for (old, _), (new, _) in zip(shots, shots[1:]): w += np.bincount((old.astype(int) * 16 + new).ravel(), minlength=256)
    w = w / w.sum() + 1e-5
    return {(o, n): w[o * 16 + n] for o in range(16) for n in range(16)}

def report(chosen, shots, frames, label):
    p = np.zeros((16, 2, 16, frames + 1), np.float32)
    share = np.zeros((16, 16))
    for o in range(16):
        p[o, :, o] = TONE[o]
        for n in range(16):
            if o != n:
                a, b, share[o, n], _ = chosen[o, n]; p[o, 0, n], p[o, 1, n] = path(o, n, a, frames), path(o, n, b, frames)
    r = flash(p, lambda o, n, rank: share[o, n] * 64 > rank + 0.5, shots)
    print(f"{label} carrés {r[0]:.2f}, 5 % pires {r[1]:.1f}, 1 % {r[2]:.1f}, écran {r[3]:.2f}", flush=True)

if __name__ == "__main__":
    t = pickle.load(open(sys.argv[1], "rb"))
    t.known = pickle.load(open(sys.argv[4], "rb")) if len(sys.argv) > 4 else {}
    t.aimed = not t.known
    for new in range(3, 8):
        for side in (0, 1): t.choose(15, side, new)
    both = [screens(9), screens(9, colour=True)]; w = frequency(both)
    frames = int(sys.argv[2])
    chosen, g = solve(t, frames, w)
    moved = [(w[k], *(t.known.get((k[0], s, k[1], v[s].strip(".")), (0, 0)) for s in (0, 1)), v[2]) for k, v in chosen.items() if k[1] not in (0, 15)]
    tested = [(p, (1 - f) * a[0] / a[1] + f * b[0] / b[1]) for p, a, b, f in moved if a[1] and b[1]]
    if tested: print(f"déjà mesurés {100 * sum(p for p, _ in tested) / sum(m[0] for m in moved):.0f} % ; erreur {(sum(p * e * e for p, e in tested) / sum(p for p, _ in tested)) ** 0.5:.2f}")
    print("trames", frames, "chemin", g.round(2))
    for label, shots in zip(("gris   ", "couleur"), both): report(chosen, shots, frames, label)
    for g in range(16): chosen[g, g] = (t.sequence(g, 0, g), t.sequence(g, 1, g), 0.5, None) # la course de plus au bord
    pickle.dump(chosen, open(sys.argv[3], "wb"))
