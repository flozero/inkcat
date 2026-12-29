# The ink test bench

A camera above the reader (`/dev/video0`), the reader over ssh (`kobo`): we send it sequences of
frames and look at where each grey ends up. Everything stays in memory; `quit` (or the end) puts the reader back as it was,
and home returns. **The screen flickers during the measurements** (the reference is GC16): do not stare at it.

Python: `uv venv v && uv pip install -p v/bin/python numpy opencv-python-headless`.

| | |
|---|---|
| `focus.py` | the sharpest focus, kept in `/tmp/ink-focus`; redo it if the camera moves |
| `push.py`, `tails.py` | the reserve: what a short push leaves, where each end of a sequence leads (`/tmp/ink-*.pkl`) |
| `learn.py batches table.pkl rests [frames]` | learns one sequence per (previous grey, extreme, wanted grey); `run-learn.sh`: several times |
| `moves.py` | the measured path, frame by frame, of a push from each grey (`/tmp/ink-moves.npy`, for `simulate.py`) |
| `forget.py` | thins out a table's measurements before learning it again in other conditions |
| `drift.py sync.pkl [colour]` | the charge of each dot over a chapter, simulated (without the reader) |
| `simulate.py table.pkl` | the flash simulated on real pages, without the reader |
| `flash.py modes colour rounds first name` | the flash of a page change, in slow motion (superimposed films, 180 to 300 frames per second) |
| `trace.py modes colour rounds first name` | **the measurement of traces**: the same page reached from two others, photo against photo (not affected by the light) |
| `tune.py sync.pkl known.pkl` | where each chosen sequence ends up, on plain squares; `sync.py` uses it (3 to 5 rounds) |
| `pick.py output.pkl name=sync.pkl...` | after `trace.py` on several versions: replaces, in the first one, the transitions that leave a trace |
| `sync.py table.pkl frames sync.pkl [known.pkl]` | places the empty frames so that all the dots change together (no flash) |
| `colour.py film name first`, then `score name` | **colour**: real pages read in a row against the same ones in GC16; how far off each (previous grey, wanted grey) is, and what is left of a speech bubble. |
| `track.py best.pkl` | the tables that track each dot (`lib/waveform_track.c`), from the learned model (`track.npz`), and its sequences for `export.py` |
| `export.py best.pkl` | writes `lib/waveform_once.c`, from the file made by `track.py` |
| `reading.py modes colour pages rests first` | real pages through the real `lib/display` (`show.c`), filmed: flash, time, trace, charge (`make kobo` first) |
| `residue.py`, `curves.py` | after `reading.py`: the error per pair of greys, the brightness frame by frame |

The modes: 0 a single pass, 1 two (like the reader). `learn.py`, `sync.py`, `tune.py`, `pick.py`, `moves.py`, `simulate.py` and `drift.py` were used for the old
sequences (one per pair of greys); the display now only uses `track.py` and `export.py`.

`ink.c` talks to the driver: the frames in `/dev/regal_waveform`, the previous state of each dot in `/dev/regal_wb`.

**Also measure a worn screen.** `show.c` drains the charge when it starts: what is measured right after is always a clean
screen. First replay a whole chapter, preferably a dark one (~100 screens), without a flash, then film.

**Note the temperature.** A one-level difference between two runs of the same code came from it (28 then 32 °C): the reader warms up while
charging. Alternate the versions in the same session, and replay a real read at the real pace (~1 s per page).

**The reference starts from a white screen.** A flash (GC16) also leaves the previous page in the greys, up to one level: comparing
a photo with the same page flashed over the previous one hides the very defect you are looking for. Everything to white, two flashes, then the page.

**Note the time spent on the previous page.** The error of the greys doubles between 1.1 and 1.8 s, then stops moving (6 s: the same).
`rest_miss` (lib/display.c) comes from seven pairs of pages, black letters on white falling into grey, corrected twice
with what was left, on these pages and in the reader.
