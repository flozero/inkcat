"""L'écart qui reste sur de vraies pages, par gris d'avant et gris voulu (les carrés presque unis)."""
import pickle, numpy as np, pages
colour, shots, kept = pickle.load(open("/tmp/ink-kept.pkl", "rb"))
def tiles(k):
    g = pages.prepare(shots[k][0], False).astype(float); t = g.reshape(105, 16, 79, 16)
    return t.mean((1, 3)), t.std((1, 3))
grey = [tiles(k) for k in range(len(shots))]
for mode in sorted({m for m, *_ in kept}):
    old = np.concatenate([grey[k - 1][0].ravel() for m, k, e in kept if m == mode]); flat = np.concatenate([(np.maximum(grey[k - 1][1], grey[k][1]) < 1.2).ravel() for m, k, e in kept if m == mode])
    new = np.concatenate([grey[k][0].ravel() for m, k, e in kept if m == mode]); e = np.concatenate([(x - np.nanmedian(x)).ravel() for m, k, x in kept if m == mode])
    print(["un temps", "deux"][mode], "; lignes : gris voulu, colonnes : gris d'avant 0, 1-5, 6-9, 10-13, 15 (nombre)")
    for a, b in [(0, 0.5), (0.5, 3), (3, 5), (5, 7), (7, 10), (10, 13.5), (14, 16)]:
        print(f"  {a:4}-{b:4}", end="")
        for c, d in [(0, 0.5), (0.5, 5.5), (5.5, 9.5), (9.5, 13.5), (14, 16)]:
            q = flat & (new >= a) & (new < b) & (old >= c) & (old < d) & ~np.isnan(e)
            print(f"  {e[q].mean():+5.2f} ({q.sum():4})" if q.sum() > 8 else "      -       ", end="")
        print()
