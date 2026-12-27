"""Un passage par page : une séquence par (gris d'avant, bord, gris voulu), corrigée page après page par la caméra.
learn.py lots table.pkl repos [trames au plus] : reprend la table si elle existe, attend repos secondes entre les
pages (3 : comme en lisant, les noirs au repos). La trace et la justesse de chaque lot sont affichées."""
import sys, pickle, pathlib
from chain import *

TABLE = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else "/tmp/ink-table.pkl")

def push_effect():
    """Ce que laisse de l'ancien gris une poussée plus courte : effet[bord, gris d'avant, poussée 0 à 13], en niveaux."""
    rows, _ = pickle.load(open("/tmp/ink-push.pkl", "rb"))
    r = np.array([(g, side == "W", n, t, v) for g, side, n, t, v, _ in rows], float)
    pushes, effect = np.unique(r[:, 2]), np.zeros((2, 16, 14))
    for side in (0, 1):
        full = np.array([np.median(r[(r[:, 1] == side) & (r[:, 2] == 13) & (r[:, 3] == t), 4]) for t in range(16)])
        for g in range(16):
            line = []
            for n in pushes:
                q = r[(r[:, 0] == g) & (r[:, 1] == side) & (r[:, 2] == n) & (r[:, 3] > 0) & (r[:, 3] < 15)]
                line.append(np.mean(q[:, 4] - full[q[:, 3].astype(int)]))
            effect[side, g] = np.interp(range(14), pushes, line)
    return effect

class Table:
    limit, rail = 99, 13 # les trames d'une séquence au plus ; celles d'un point qui va au noir ou au blanc

    def __init__(self, tone):
        self.tone, self.effect = tone, push_effect()
        self.tails, _ = pickle.load(open("/tmp/ink-tails.pkl", "rb"))
        self.fix = np.zeros((16, 2, 16)) # ce que la caméra a corrigé
        self.tried = {} # (couple, poussée, fin) : somme et nombre des arrivées vues
        self.choice = {}
        for old in range(16):
            for side in (0, 1):
                for new in range(16): self.choose(old, side, new)

    # Le bruit d'une arrivée selon la poussée (why.py) : trop courte, elle garde aussi la page d'avant-avant.
    NOISE = np.interp(range(14), [1, 4, 7, 10, 13], [1.13, 0.85, 0.64, 0.6, 0.57])

    weight = 0.0 # ce que coûte une trame de charge, en niveaux
    POTENTIAL = [0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 10, 10, 11, 11, 12, 13] # celle des modes d'origine, du noir à chaque gris

    def charge(self, old, side, new, n, tail):
        pushed = tail.count("W") - tail.count("B") + (n if side else -n)
        return pushed - self.POTENTIAL[new] + self.POTENTIAL[old]

    aimed = False # à l'export seulement

    def aim(self, old, new):
        """Un point resté blanc longtemps va plus loin vers le sombre que dans nos carrés (residue.py, trois passages :
        0,5 à 1 niveau) : on vise plus clair d'autant."""
        return 0.7 if self.aimed and old == 15 and 3 <= new <= 7 else 0

    def lands(self, old, side, new, n, tail):
        """L'arrivée attendue : le modèle, plus ce que la caméra a déjà vu de cette séquence, ou à défaut du couple."""
        guess = self.tails[(side, tail)][0] + self.effect[side, old, n] + self.fix[old, side, new]
        total, count = self.tried.get((old, side, new, n, tail), (0, 0))
        return (guess * 1.5 + total) / (1.5 + count)

    def choose(self, old, side, new):
        if new in (0, 15): # le bord lui-même : la poussée entière, et rien d'autre
            far = 15 - old if new else old # le bord : toute la course de loin ; moins de près (la charge)
            self.choice[(old, side, new)] = (self.rail if not self.weight or not far else min(self.rail, 5 + far * 8 // 13), "", None); return
        best, cost = None, 1e9
        for (s, tail) in self.tails:
            if s != side: continue
            for n in range(max(0, min(14, self.limit - len(tail) + 1))):
                lands = self.lands(old, side, new, n, tail)
                c = np.hypot(lands - self.tone[new] - self.aim(old, new), self.NOISE[n]) + 0.015 * (n + len(tail)) + self.weight * abs(self.charge(old, side, new, n, tail))
                if c < cost: best, cost = (n, tail, lands), c
        self.choice[(old, side, new)] = best

    def sequence(self, old, side, new):
        n, tail, _ = self.choice[(old, side, new)]
        return ("W" if new == 15 else "B" if new == 0 else "BW"[side]) * n + tail

    def learn(self, old, side, new, m, tone):
        for o in range(16):
            for s in (0, 1):
                for g in range(1, 15):
                    q = m[(old == o) & (side == s) & (new == g)]
                    if o == g or not len(q): continue
                    n, tail, _ = self.choice[(o, s, g)]
                    total, count = self.tried.get((o, s, g, n, tail), (0, 0))
                    self.tried[(o, s, g, n, tail)] = total + q.sum(), count + len(q)
                    gaps = [(t - c * (self.tails[(s, k[4])][0] + self.effect[s, o, k[3]]), c) for k, (t, c) in self.of(o, s, g)]
                    self.fix[o, s, g] = sum(x[0] for x in gaps) / (sum(x[1] for x in gaps) + 2)
                    self.choose(o, s, g)

    def of(self, o, s, g):
        return [((o, s, g, n, tail), self.tried[(o, s, g, n, tail)]) for n in range(14) for (side, tail) in self.tails if side == s and (o, s, g, n, tail) in self.tried]

def like_pages(rng, n):
    """Des gris répartis comme sur des pages : souvent blanc ou noir (qui le restent parfois plusieurs pages)."""
    return np.where(rng.random(n) < 0.5, rng.choice([15, 15, 0], n), rng.integers(1, 15, n))

def shortest(old, new, charge, rng):
    """Le bord qui éloigne le moins du chemin direct ; près du milieu, au hasard, pour que l'écran garde son ton."""
    lean = 0 if charge is None else np.clip(charge * 4, -96, 96) # trop de charge vers le blanc : par le noir
    return (8 * (old + new) + rng.integers(0, 64, len(new)) - lean > 152).astype(int) # comme lib/display.c

if __name__ == "__main__":
    sys.modules["learn"] = sys.modules["__main__"] # la table se relit depuis les autres scripts
    rest = float(sys.argv[3]) if len(sys.argv) > 3 else 1.0
    b = Bench(rest=1.0)
    try:
        t = pickle.load(open(TABLE, "rb")) if TABLE.exists() else Table(b.tone)
        if len(sys.argv) > 4:
            t.limit = int(sys.argv[4]); t.rail = min(13, t.limit)
        t.weight = 0.03
        for key in [(o, s, g) for o in range(16) for s in (0, 1) for g in range(16)]: t.choose(*key)
        b.tone = t.tone # la même cible d'une fois à l'autre
        rng = np.random.default_rng(int(time.time()))
        for lot in range(int(sys.argv[1]) if len(sys.argv) > 1 else 5):
            way = Once(b, t.sequence, None)
            old = like_pages(rng, b.n); b.show(old); time.sleep(max(0.9, rest)); b.rescale(old)
            O, S, N, M, charge = [], [], [], [], np.zeros(b.n)
            for page in range(5):
                new = like_pages(rng, b.n); side = shortest(old, new, charge, rng)
                way.choose = lambda *a: side
                way.page(old, new, charge, rng); time.sleep(rest)
                O.append(old); S.append(side); N.append(new); M.append(b.measure(12)); old = new
            O, S, N, M = map(np.concatenate, (O, S, N, M))
            e = M - b.tone[N]; k = O != N
            print(f"lot {lot}: écart {e[k].mean():+.2f} ± {e[k].std():.2f}, trace {np.polyfit(b.tone[O[k]], e[k], 1)[0] * 15:+.2f}, trames {np.mean([len(t.sequence(*x)) for x in zip(O[k], S[k], N[k])]):.1f}", flush=True)
            P = np.concatenate([np.full(b.n, -1), O[:-b.n]]) # l'avant-avant-dernier gris
            t.log = getattr(t, "log", []) + [(int(o), int(s), int(n), int(p), float(x), *t.choice[(o, s, n)][:2]) for o, s, n, p, x in zip(O[k], S[k], N[k], P[k], e[k])]
            t.learn(O, S, N, M, b.tone)
            pickle.dump(t, open(TABLE, "wb"))
    finally: b.close()
