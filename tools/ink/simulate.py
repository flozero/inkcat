"""Le flash d'une page à l'autre, simulé trame par trame (sans la liseuse) : simulate.py best.pkl [couleur].
L'encre : les trajets mesurés, une poussée depuis chaque gris (moves.py), puis la fin depuis le bord (tails.py). Pour chaque façon de choisir le bord : par carré de 16 points, ce qui dépasse du chemin entre l'ancien ton et le
nouveau (moyenne, et les 5 % pires), et pour tout l'écran."""
import sys, pickle, numpy as np
import learn, __main__
from pages import *
__main__.Table = learn.Table

tails, TONE = pickle.load(open("/tmp/ink-tails.pkl", "rb"))
MOVES = np.load("/tmp/ink-moves.npy") # [gris][sens][trames 0 à 8] : le trajet mesuré d'une poussée (moves.py)
TONE = MOVES[:, 0, 0]
RAIL = (-0.5, 15.8)

def push(grey, side, n):
    """Le ton après n trames vers un bord, en partant du gris affiché."""
    return MOVES[grey, side, n] if n <= 8 else RAIL[side] + (MOVES[grey, side, 8] - RAIL[side]) * 0.6 ** (n - 8)

def after(side, tail):
    """Le ton après la fin tail, partie du bord side. Pas mesurée : la plus longue connue, puis comme une poussée."""
    s = tail
    while (side, s) not in tails: s = s[:-1]
    level = tails[side, s][0]
    for c in tail[len(s):]:
        way = MOVES[:, "BW".index(c)]; level = float(np.interp(level, way[:, 1], way[:, 2]))
    return level

def path(old, new, s, frames):
    """Les tons, trame par trame, d'une séquence calée à la fin ; elle finit au gris voulu (l'erreur du modèle étalée)."""
    v, first, n, tail = [TONE[old]] * (frames - len(s) + 1), s.strip(".")[:1], 0, ""
    side = "BW".find(first)
    for c in s:
        if c == first and not tail: n += 1
        elif c != ".": tail += c
        if not n: v.append(v[-1]); continue
        level = push(old, side, n)
        if tail: level = after(side, tail) + (level - after(side, "")) * 0.6 ** len(tail) # ce qu'il reste d'une poussée courte
        v.append(level)
    v = np.array(v); miss = TONE[new] - v[-1]
    moved = np.array([c != "." for c in s], float).cumsum()
    if len(s) and moved[-1]: v[-len(s):] += miss * (moved / moved[-1]) ** 2
    return v

def paths(sequence, frames=14):
    p = np.zeros((16, 2, 16, frames + 1), np.float32)
    for o in range(16):
        for s in (0, 1):
            for n in range(16): p[o, s, n] = TONE[o] if o == n else path(o, n, sequence(o, s, n), frames)
    return p

def tiles(v): return v[:H // 16 * 16, :W // 16 * 16].reshape(H // 16, 16, W // 16, 16).mean((1, 3))

def flash(p, rule, shots):
    x, y, rows = np.arange(W)[None], np.arange(H)[:, None], []
    for (old, _), (new, top) in zip(shots, shots[1:]):
        rank = BAYER[(y + top) & 7, x & 7]
        old, new = old.astype(int), new.astype(int)
        code = old * 32 + rule(old, new, rank).astype(int) * 16 + new
        flat = p.reshape(512, -1)
        t = np.array([tiles(flat[code, f]) for f in range(flat.shape[1])])
        low, high = np.minimum(t[0], t[-1]), np.maximum(t[0], t[-1])
        over = np.maximum(t - high, low - t).max(0).clip(0)
        m = t.mean((1, 2))
        rows.append([over.mean(), np.percentile(over, 95), np.percentile(over, 99), max(m.max() - max(m[0], m[-1]), min(m[0], m[-1]) - m.min())])
    return np.mean(rows, 0)

RULES = {
    "le plus court (actuel)": lambda o, n, r: 8 * (o + n) + r > 152,
    "proportionnel": lambda o, n, r: (o + n) * 64 / 30 > r + 0.5,
    "proportionnel, vers le nouveau": lambda o, n, r: n * 64 / 15 > r + 0.5,
}
if __name__ == "__main__":
    t = pickle.load(open(sys.argv[1], "rb"))
    p = paths(t.sequence)
    for colour in (False, True):
        shots = screens(9, colour=colour)
        for name, rule in RULES.items():
            r = flash(p, rule, shots)
            print(f"{'couleur' if colour else 'gris':8}{name:32} carrés {r[0]:.2f}, 5 % pires {r[1]:.1f}, 1 % {r[2]:.1f}, écran {r[3]:.2f}", flush=True)
