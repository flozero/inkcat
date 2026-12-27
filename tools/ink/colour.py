"""Best en couleur, sur de vraies pages : où la page d'avant se voit encore dans la suivante. « make kobo » avant.
  colour.py film nom premier    neuf pages lues à la suite, sans flash, puis les mêmes après un flash (GC16) : 80 secondes
  colour.py score nom...        l'erreur de chaque couple (gris d'avant, gris voulu), en niveaux, toutes les séries de ce nom
Une bulle laisse une trace si « du blanc » (la bulle), « du noir » (son texte) et « des autres » n'arrivent pas au même
ton : c'est cet écart qu'on réduit, dans lib/waveform_once.c. Une séquence trop sombre : un B de moins, ou un W de plus.
Les carrés unis de tune.py ne suffisent pas : du blanc, une vraie page arrive 0,7 niveau plus sombre qu'eux."""
import sys, glob, time, numpy as np, cv2
from reading import *
from flash import Marks
import pages

PAGES, SCALE, TILE = 9, 4, 8 # la photo redressée : un point sur SCALE ; un carré : TILE points de l'écran
GREYS = [0, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15] # ceux des pages (pages.prepare)
# Ce que chaque canal de la caméra (bleu, vert, rouge) voit des points sous le filtre rouge, vert et bleu de l'écran.
MIX = np.array([[.23, .33, .44], [.25, .44, .31], [.46, .24, .30]])

def film(name, first):
    cam, show = Camera(colour=True), Marks()
    try:
        H_, _ = calibrate(show, cam, "/tmp/ink-H.npy")
        view, shots = View(H_), rgb_screens(PAGES, first=first)
        flat = np.diag([1 / SCALE, 1 / SCALE, 1]) @ np.linalg.inv(H_)
        for k, (page, _) in enumerate(shots): show.page(k, page)
        def go(k): show.show(k, 1, 2, shots[k][1]); show.shown()
        def photo():
            time.sleep(0.75)
            p = cam.photo(8)
            return cv2.warpPerspective(p / p[view.shell].mean((0, 1)), flat, (W // SCALE, H // SCALE), flags=cv2.INTER_AREA)
        go(0); show.ask("flash")
        for k in range(1, PAGES): go(k)
        after, clean = [], []
        for k in range(PAGES): go(k); after.append(photo())
        print("charge", show.ask("charge"))
        for k in range(PAGES): go(k); show.ask("flash"); clean.append(photo())
        np.savez_compressed(f"/tmp/ink-colour-{name}-{first}.npz", after=np.float32(after), clean=np.float32(clean), first=first)
    finally: show.close(); cam.close()

def tiles(x, n):
    h, w = x.shape[0] // n, x.shape[1] // n
    return x[:h * n, :w * n].reshape(h, n, w, n, *x.shape[2:]).mean((1, 3)).reshape(h * w, *x.shape[2:])

def equations(path):
    """Les moindres carrés d'une série : pour chaque carré et chaque canal, la part de chaque couple contre l'écart au GC16."""
    d = np.load(path); after, clean = d["after"], d["clean"]
    states = [pages.prepare(page, True).astype(int) for page, _ in rgb_screens(PAGES, first=int(d["first"]))]
    seen = clean.min((0, 3)) > 0.02
    unit = (np.percentile(clean[:, seen], 99, (0, 1)) - np.percentile(clean[:, seen], 1, (0, 1))) / 15
    good = tiles(cv2.erode(np.uint8(seen), np.ones((9, 9))).astype(float), TILE // SCALE) == 1
    y, x = np.indices((H, W)); under = (x + y + 1) % 3; square = y // TILE * (W // TILE) + x // TILE
    left, right, share = np.zeros((256, 256)), np.zeros(256), np.zeros(256)
    for k in range(1, PAGES):
        pair = states[k - 1] * 16 + states[k]
        # La lumière de la pièce change d'une photo à l'autre : le blanc resté blanc donne l'exposition.
        still = good & (tiles((pair == 255).astype(float), TILE) > 0.97)
        if still.sum() < 150: continue
        a, c = tiles(after[k], TILE // SCALE), tiles(clean[k], TILE // SCALE)
        error = np.clip((a / np.median(a[still] / c[still], 0) - c) / unit, -3, 3)
        for channel in range(3):
            weight = MIX[channel][under] * 3 / TILE ** 2
            part = np.bincount((square * 256 + pair).ravel(), weight.ravel(), len(good) * 256).reshape(-1, 256)[good]
            left += part.T @ part; right += part.T @ error[good, channel]; share += (part ** 2).sum(0)
    return left, right, share

def score(name):
    files = sorted(glob.glob(f"/tmp/ink-colour-{name}-*.npz"))
    left, right, share = [sum(v) for v in zip(*map(equations, files))]
    error = np.linalg.solve(left + 4 * np.eye(256), right).reshape(16, 16); share = share.reshape(16, 16)
    error -= error[15, 15]
    print(f"\n{name}, {len(files)} séries\navant\\voulu" + "".join(f"{g:6}" for g in GREYS))
    for old in GREYS:
        print(f"{old:11}" + "".join(f"{error[old, new]:+6.1f}" if share[old, new] > 12 * len(files) else "     ." for new in GREYS))
    weight = share[:, 1:14].sum(0); mean = lambda e: np.average(e, weights=weight)
    white, black = mean(error[15, 1:14]), mean(error[0, 1:14])
    other = mean(np.average(error[1:14, 1:14], 0, share[1:14, 1:14] + 1e-6))
    print(f"vers une couleur : du blanc {white:+.2f}, du noir {black:+.2f}, des autres {other:+.2f}")
    print(f"la trace d'une bulle : contre son texte {black - white:+.2f}, contre le reste {other - white:+.2f}")

if __name__ == "__main__":
    if sys.argv[1] == "film": film(sys.argv[2], int(sys.argv[3]))
    else: [score(name) for name in sys.argv[2:]]
