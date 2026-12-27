"""Des pages au hasard à la suite, sans flash entre elles : Best actuel contre un seul passage par page.
Pour chaque façon : l'écart au gris de GC16, la trace (l'écart qui suit le gris d'avant), le flash filmé, la charge."""
import sys, pickle
from bench import *
from push import BLACK, WHITE

net = lambda s: s.count("W") - s.count("B")
POTENTIAL = np.array([0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 10, 10, 11, 11, 12, 13]) # la charge de chaque gris de GC16

class Now:
    """Best aujourd'hui : tout au bord (13 trames), puis au gris. Le bord : au hasard selon le ton, comme la trame."""
    def __init__(self, b):
        self.b, self.t = b, {}
        for old in range(16):
            if old != 0: self.t[(2 * old, 0)] = "B" * 13
            if old != 15: self.t[(2 * old, 30)] = "W" * 13
        for g in range(1, 15): self.t[(0, 2 * g)], self.t[(30, 2 * g)] = BLACK[g], WHITE[g]
        b.ink.wave(self.t)
    def page(self, old, new, charge, rng):
        rail = np.where(new >= 15, 15, np.where(new <= 0, 0, np.where(rng.random(len(new)) * 15 < new - 1, 15, 0)))
        ms = self.b.show(rail, OURS, 0) + self.b.show(new, OURS, 0)
        for i, (o, r, n) in enumerate(zip(old, rail, new)): charge[i] += net(self.t.get((2 * o, 2 * r), "")) + net(self.t.get((2 * r, 2 * n), ""))
        charge -= POTENTIAL[new] - POTENTIAL[old]
        return ms

class Once:
    """Un seul passage : la séquence dépend du gris d'avant, du gris voulu et du bord choisi (état d'avant réécrit)."""
    def __init__(self, b, sequence, choose):
        self.b, self.choose, self.t = b, choose, {}
        for old in range(16):
            for side in (0, 1):
                for new in range(16): self.t[(2 * old + side, 2 * new)] = sequence(old, side, new)
        b.ink.wave(self.t)
    def page(self, old, new, charge, rng):
        side = self.choose(old, new, charge, rng)
        code = 2 * old + side
        self.b.codes(np.where(old == new, 2 * old, code)) # un gris qui ne change pas ne bouge pas
        ms = self.b.show(new, OURS, 0)
        for i, (c, o, n) in enumerate(zip(code, old, new)): charge[i] += net(self.t[(c, 2 * n)]) if o != n else 0
        charge -= POTENTIAL[new] - POTENTIAL[old]
        return ms

def run(b, make, name, pages=7, seed=5):
    rng = np.random.default_rng(seed)
    old = rng.integers(0, 16, b.n); b.show(old); time.sleep(b.rest)
    way, charge, out = make(b), np.zeros(b.n), []
    for page in range(pages):
        new = rng.integers(0, 16, b.n)
        if page == 1:
            ms, frames = b.cam.film(lambda: way.page(old, new, charge, rng), 1.6)
            film = np.array([(t, *b.tones(f)) for t, f in frames])
        else:
            ms = way.page(old, new, charge, rng); time.sleep(b.rest)
        m = b.measure(12); error = m - b.tone[new]
        out.append((old.copy(), new.copy(), m)); old = new
    o, n, m = (np.concatenate([p[i] for p in out[1:]]) for i in range(3))
    error = m - b.tone[n]
    bias = np.array([error[n == g].mean() for g in range(16)]); left = error - bias[n]
    ghost = np.polyfit(b.tone[o], left, 1)[0] * 15 # l'écart entre un ancien noir et un ancien blanc
    t, v = film[:, 0], film[:, 1:]; a, z = v[t < 0.02].mean(0), v[-10:].mean(0)
    over = np.clip(np.maximum(v - np.maximum(a, z), np.minimum(a, z) - v), 0, None) # sorti du chemin direct
    mean = v.mean(1); whole = max(mean.max() - max(a.mean(), z.mean()), min(a.mean(), z.mean()) - mean.min())
    moving = np.abs(v - z).mean(1) > 0.08 * np.abs(a - z).mean() + 0.12
    print(f"{name:26} encre {ms:4} ms, visible {1000 * (t[moving].max() - t[(np.abs(v - a).mean(1) > 0.4)].min()):4.0f} ms | justesse : biais {np.abs(bias).mean():.2f}, reste {left.std():.2f} | trace {ghost:+.2f}"
          f" | flash : point {over.max(0).mean():.1f}, écran {whole:.2f} | charge {charge.mean():+.1f} ± {charge.std():.1f} en {pages} pages")
    return dict(out=out, bias=bias, film=film, charge=charge, tone=b.tone)
