"""export.py best.pkl : écrit lib/waveform_once.c avec les séquences de track.py."""
import sys, pickle, pathlib
out = ["// Écrit par tools/ink/export.py : les séquences de Best (lib/waveform.h). Le code d'un point y est sa poussée (track.py).",
       "// [ligne][côté][gris voulu] : le code est 2 * la ligne + le côté.",
       '#include "waveform.h"', "", "const char *const once_sequences[16][2][16] = {"]
chosen = pickle.load(open(sys.argv[1], "rb"))
# Le gris 14, que les pages n'ont pas : du blanc au blanc, ou du noir au noir, pour rendre la charge (display.c, to_edge).
chosen[14, 15] = ("W" * 6, "W" * 12, 0)
chosen[14, 0] = ("B" * 6, "B" * 12, 0)
for row in range(16):
    out.append(f"    {{ // {row}")
    for side in (0, 1): out.append("        {" + ", ".join(f'"{chosen[row, new][side]}"' for new in range(16)) + "},")
    out.append("    },")
out.append("};")
(pathlib.Path(__file__).parents[2] / "lib/waveform_once.c").write_text("\n".join(out) + "\n")
