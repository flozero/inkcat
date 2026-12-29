# Le banc d'essai de l'encre

Une caméra au-dessus de la liseuse (`/dev/video0`), la liseuse en ssh (`kobo`) : on lui envoie des séquences de
trames, on regarde où arrive chaque gris. Tout reste en mémoire ; `quit` (ou la fin) remet la liseuse comme avant,
l'accueil revient. **L'écran clignote pendant les mesures** (la référence est GC16) : ne pas le fixer.

Python : `uv venv v && uv pip install -p v/bin/python numpy opencv-python-headless`.

| | |
|---|---|
| `focus.py` | la mise au point la plus nette, gardée dans `/tmp/ink-focus` ; à refaire si la caméra bouge |
| `push.py`, `tails.py` | la réserve : ce que laisse une poussée courte, où mène chaque fin de séquence (`/tmp/ink-*.pkl`) |
| `learn.py lots table.pkl repos [trames]` | apprend une séquence par (gris d'avant, bord, gris voulu) ; `run-learn.sh` : plusieurs fois |
| `moves.py` | le trajet mesuré, trame par trame, d'une poussée depuis chaque gris (`/tmp/ink-moves.npy`, pour `simulate.py`) |
| `forget.py` | allège les mesures d'une table avant de la réapprendre dans d'autres conditions |
| `drift.py sync.pkl [couleur]` | la charge de chaque point au fil d'un chapitre, simulée (sans la liseuse) |
| `simulate.py table.pkl` | le flash simulé sur de vraies pages, sans la liseuse |
| `flash.py modes couleur tours premier nom` | le flash d'un changement de page, au ralenti (films superposés, 180 à 300 images par seconde) |
| `trace.py modes couleur tours premier nom` | **la mesure des traces** : la même page atteinte depuis deux autres, photo contre photo (insensible à la lumière) |
| `tune.py sync.pkl known.pkl` | où arrive chaque séquence choisie, sur des carrés unis ; `sync.py` s'en sert (3 à 5 tours) |
| `pick.py sortie.pkl nom=sync.pkl...` | après `trace.py` sur plusieurs versions : remplace, dans la première, les passages qui laissent une trace |
| `sync.py table.pkl trames sync.pkl [known.pkl]` | place les trames vides pour que tous les points changent ensemble (pas de flash) |
| `colour.py film nom premier`, puis `score nom` | **la couleur** : de vraies pages lues à la suite contre les mêmes en GC16 ; de combien chaque (gris d'avant, gris voulu) se trompe, et ce qui reste d'une bulle. |
| `track.py best.pkl` | les tables du suivi de chaque point (`lib/waveform_track.c`), depuis le modèle appris (`track.npz`), et ses séquences pour `export.py` |
| `export.py best.pkl` | écrit `lib/waveform_once.c`, depuis le fichier de `track.py` |
| `reading.py modes couleur pages repos premier` | de vraies pages par le vrai `lib/display` (`show.c`), filmées : flash, temps, trace, charge (`make kobo` avant) |
| `residue.py`, `curves.py` | après `reading.py` : l'écart par couple de gris, la luminosité image par image |

Les modes : 0 un seul passage, 1 deux (comme le lecteur). `learn.py`, `sync.py`, `tune.py`, `pick.py`, `moves.py`, `simulate.py` et `drift.py` ont servi aux anciennes
séquences (une par paire de gris) ; l'affichage n'utilise plus que `track.py` et `export.py`.

`ink.c` parle au driver : les trames dans `/dev/regal_waveform`, l'état d'avant de chaque point dans `/dev/regal_wb`.

**Mesurer aussi un écran usé.** `show.c` vide la charge en démarrant : ce qu'on mesure juste après est toujours un écran
propre. Rejouer d'abord un chapitre entier, sombre de préférence (~100 écrans), sans flash, puis filmer.

**Noter la température.** Un écart d'un niveau entre deux essais du même code venait d'elle (28 puis 32 °C) : la liseuse chauffe en
charge. Alterner les versions dans la même séance, et rejouer une vraie lecture au vrai rythme (~1 s par page).
