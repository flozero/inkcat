"""Les vrais écrans d'un chapitre (pages/, des .jpg à fournir), préparés comme lib/display_prepare.c le fait pour Best : gris 0 à 15."""
import pathlib, numpy as np, cv2
W, H = 1264, 1680
BAYER = np.array([[0,32,8,40,2,34,10,42],[48,16,56,24,50,18,58,26],[12,44,4,36,14,46,6,38],[60,28,52,20,62,30,54,22],
                  [3,35,11,43,1,33,9,41],[51,19,59,27,49,17,57,25],[15,47,7,39,13,45,5,37],[63,31,55,23,61,29,53,21]])
GAMMA = float(next(l.split()[2] for l in (pathlib.Path(__file__).parents[2] / "lib/display_prepare.c").read_text().splitlines() if l.startswith("#define BEST_GAMMA")))

def prepare(rgb, colour=False):
    c = rgb.astype(np.int32); luma = (77 * c[..., 0] + 150 * c[..., 1] + 29 * c[..., 2]) >> 8
    around = luma.copy(); around[1:-1, 1:-1] = (luma[1:-1, :-2] + luma[1:-1, 2:] + luma[:-2, 1:-1] + luma[2:, 1:-1]) >> 2
    v = luma
    if colour:
        y, x = np.indices(luma.shape); own = np.take_along_axis(c, ((x + y + 1) % 3)[..., None], 2)[..., 0]
        high, low, gain = c.max(2) - luma, luma - c.min(2), np.full(luma.shape, 1.5)
        gain = np.where(high > 0, np.minimum(gain, (255 - luma) / np.maximum(high, 1)), gain)
        gain = np.where(low > 0, np.minimum(gain, luma / np.maximum(low, 1)), gain)
        v = luma + (own - luma) * gain
    v = np.clip(v + luma - around, 0, 255)
    g = np.rint(np.clip((v - 16) / 219, 0, 1) ** GAMMA * 15).astype(np.uint8)
    g[g == 14] = 15; g[g == 2] = 0
    return g

def screens(count, step=1400, first=1, colour=False):
    """count écrans du chapitre, décalés de step lignes : (gris, la ligne du haut)."""
    strip, out, k = np.zeros((0, W, 3), np.uint8), [], first
    files = sorted((pathlib.Path(__file__).parents[2] / "pages").glob("*.jpg"))
    while len(out) < count:
        top = len(out) * step
        while len(strip) < top + H:
            p = cv2.cvtColor(cv2.imread(str(files[k % len(files)])), cv2.COLOR_BGR2RGB); k += 1
            strip = np.vstack([strip, cv2.resize(p, (W, p.shape[0] * W // p.shape[1]), interpolation=cv2.INTER_AREA)])
        out.append((prepare(strip[top:top + H], colour), top))
    return out
