"""Garder, pour chaque passage d'un gris à un autre, la séquence qui laisse le moins de trace sur de vraies pages :
pick.py sortie.pkl nom=sync.pkl [nom=sync.pkl...]. La première version sert de base ; chacune a été mesurée par
trace.py sous ce nom (/tmp/ink-trace-NOM-*). Un passage n'est remplacé que s'il laisse une trace, et pas par un qui
sort plus du chemin commun (le flash)."""
import sys, glob, pickle
from simulate import *

h, w = H // 16, W // 16
TILE = np.arange(h).repeat(16)[:, None] * w + np.arange(w).repeat(16)[None]
PATH = np.array([0, 0, 0, 0, 0, .08, .28, .47, .63, .75, .85, .89, .94, .97, .99, 1, 1, 1]) # le chemin de sync.py, 17 trames

def parts(old, new):
    """La part de chaque couple (ancien, nouveau) dans chaque carré."""
    code = (old.astype(int) * 16 + new)[:h * 16, :w * 16]
    return np.bincount(TILE.ravel() * 256 + code.ravel(), minlength=h * w * 256).reshape(h * w, 256) / 256

def errors(name):
    """La trace de chaque couple, en niveaux, et combien les pages en montrent."""
    A, Y = [], []
    for f in glob.glob(f"/tmp/ink-trace-{name}-*-3-1.npz"):
        d = np.load(f); s = [g for g, _ in screens(3, first=int(d["first"]))]
        for k in range(3):
            y = d[f"d{k}"].ravel(); ok = ~np.isnan(y)
            A.append(np.c_[parts(s[(k + 1) % 3], s[k]) - parts(s[(k + 2) % 3], s[k]), np.ones(h * w)][ok]); Y.append(y[ok])
    A, Y = np.concatenate(A), np.concatenate(Y)
    c = np.linalg.solve(A.T @ A + np.diag([8.0] * 256 + [0.01]), A.T @ Y)[:256]
    return c.reshape(16, 16), (A[:, :256] ** 2).sum(0).reshape(16, 16)

def leaves(v, o, n):
    """De combien la moyenne des points sort du chemin commun."""
    mean = (1 - v[2]) * path(o, n, v[0], 17) + v[2] * path(o, n, v[1], 17)
    return np.abs(mean - TONE[o] - (TONE[n] - TONE[o]) * PATH).max()

if __name__ == "__main__":
    names, files = zip(*[a.split("=") for a in sys.argv[2:]])
    sets = [pickle.load(open(f, "rb")) for f in files]; seen = [errors(n) for n in names]
    out = dict(sets[0])
    for o in range(16):
        for n in range(1, 15):
            if o == n or abs(seen[0][0][o, n]) < 0.5 or seen[0][1][o, n] < 1: continue
            known = [i for i in range(len(sets)) if seen[i][1][o, n] >= 1]
            best = min(known, key=lambda i: abs(seen[i][0][o, n]) + 0.35 * max(leaves(sets[i][o, n], o, n) - leaves(sets[0][o, n], o, n), 0))
            out[o, n] = sets[best][o, n]
            if best: print(f"{o} -> {n} : {seen[0][0][o, n]:+.1f}, pris dans {names[best]} ({seen[best][0][o, n]:+.1f})")
    pickle.dump(out, open(sys.argv[1], "wb"))
