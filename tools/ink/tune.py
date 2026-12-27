"""Mesurer où arrive vraiment chaque séquence choisie : tune.py sync.pkl known.pkl [suites]. Des pages à la suite, sans flash
entre elles (comme en lisant) ; chaque carré prend un couple de gris et un bord. known.pkl garde, par (ancien, bord, nouveau,
séquence), la somme et le nombre des erreurs ; sync.py s'en sert pour choisir mieux. Puis refaire sync.py, et ainsi de suite."""
import sys, pickle
from bench import *

GREYS = np.array([0, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15]) # display_prepare.c n'emploie ni 2 ni 14

def learn(known, h, chosen, tone):
    """Sépare ce qui vient de la séquence de ce qui vient de l'endroit de l'écran (la lumière de la pièce)."""
    cell, old, side, new, e = h[:, 1].astype(int), h[:, 4].astype(int), h[:, 5].astype(int), h[:, 6].astype(int), h[:, 8]
    still, key = old == new, old * 32 + side * 16 + new
    key[still] = 9000 + new[still]; _, key = np.unique(key, return_inverse=True)
    x, place = np.c_[np.ones(len(h)), (tone[new] - 7) / 7], np.zeros(len(h))
    for _ in range(40):
        of = np.bincount(key, e - place) / (np.bincount(key) + 0.5); seq = of[key]
        for c in np.unique(cell):
            q = cell == c; place[q] = x[q] @ np.linalg.solve(x[q].T @ x[q] + 0.5 * np.eye(2), x[q].T @ (e - seq)[q])
    clean = e - place
    for o, s, n, v in zip(old, side, new, clean):
        if o == n: continue
        k = (int(o), int(s), int(n), chosen[o, n][s].strip(".")); total, count = known.get(k, (0.0, 0))
        known[k] = (total + float(np.clip(v, -4, 4)), count + 1)
    grey = ~still & (new > 0) & (new < 15)
    print(f"{grey.sum()} arrivées ; erreur propre aux séquences {seq[grey].std():.2f}, au hasard {(clean - seq)[grey].std():.2f}, gris inchangés {clean[still & (new > 0) & (new < 15)].std():.2f}")

if __name__ == "__main__":
    chosen, path = pickle.load(open(sys.argv[1], "rb")), pathlib.Path(sys.argv[2])
    known = pickle.load(open(path, "rb")) if path.exists() else {}
    b, history = Bench(rest=0.9), []
    try:
        rng = np.random.default_rng(int(time.time()))
        b.ink.wave({(2 * o + s, 2 * n): v[s] for (o, n), v in chosen.items() for s in (0, 1)})
        def greys(): return np.where(rng.random(b.n) < 0.25, rng.choice([0, 15], b.n), rng.choice(GREYS, b.n))
        for chain in range(int(sys.argv[3]) if len(sys.argv) > 3 else 5):
            old = greys(); b.show(old); time.sleep(0.9); b.rescale(old)
            before, was, way = b.measure(10) - b.tone[old], np.full(b.n, -1), np.zeros(b.n, int) # l'erreur, le gris et le bord d'avant
            for page in range(4):
                new, side = greys(), rng.integers(0, 2, b.n)
                b.codes(np.where(old == new, 2 * old, 2 * old + side)); b.show(new, OURS, 0); time.sleep(0.9)
                e = b.measure(10) - b.tone[new]
                still = (old == new) & ((new == 0) | (new == 15))
                e = e - np.median(e[still]) if still.sum() > 5 else e # la lumière de la pièce
                history.append(np.c_[np.full(b.n, page), np.arange(b.n), was, way, old, side, new, before, e])
                was, way, before, old = np.where(old == new, was, old), np.where(old == new, way, side), e, new
    finally: b.close()
    history = np.concatenate(history); learn(known, history, chosen, b.tone); pickle.dump(known, open(path, "wb"))
    pickle.dump((history, chosen, b.tone), open(f"/tmp/ink-history-{int(time.time())}.pkl", "wb")) # page, carré, avant-avant, son bord, ancien, bord, nouveau, erreurs
