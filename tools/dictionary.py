#!/usr/bin/env python3
"""Fabrique dict/en-fr.txt, le dictionnaire anglais-français des livres (lu par apps/livres/dict.c).

  tools/dictionary.py en-fr.sqlite3 infl.txt

en-fr.sqlite3 : WikDict (le Wiktionnaire), https://download.wikdict.com/dictionaries/sqlite/2/
infl.txt : AGID, les formes des mots (went → go), http://wordlist.aspell.net/other/
Leurs licences : dict/LICENSE.txt.

Une ligne : le mot cherché en minuscules, le mot du dictionnaire, ses traductions (séparés par des tabulations).
« left » a deux lignes : leave (partir…) et left (gauche…), le plus utile d'abord. Triées par octets, pour une
recherche par dichotomie. Les expressions (avec une espace) n'y sont pas : on cherche un mot.
"""
import re
import sqlite3
import sys
from pathlib import Path

OUTPUT = Path(__file__).resolve().parent.parent / "dict" / "en-fr.txt"
MAX_WORDS = 3   # les mots du dictionnaire pour une même forme
WEAK_SCORE = 20  # une traduction peu sûre (« is » : faire) : la forme de base suffit
DOUBTFUL = 2     # le rang d'une forme gardée seulement s'il n'y a rien d'autre
CONTRACTIONS = {
    "ain't": "be", "aren't": "be", "isn't": "be", "wasn't": "be", "weren't": "be", "can't": "can", "couldn't": "can",
    "didn't": "do", "doesn't": "do", "don't": "do", "hadn't": "have", "hasn't": "have", "haven't": "have",
    "mightn't": "might", "mustn't": "must", "needn't": "need", "shan't": "shall", "shouldn't": "should",
    "won't": "will", "wouldn't": "would",
}


def clean(text):
    text = re.sub(r"\[\[(?:[^]|]*\|)?([^]]*)\]\]", r"\1", text)  # [[lien|texte]] du Wiktionnaire
    return " ".join(re.sub(r"<[^>]*>", "", text).split())


def read_words(path):
    """Le mot → (ses traductions, leur score, son importance)."""
    words = {}
    rows = sqlite3.connect(path).execute(
        "SELECT written_rep, trans_list, max_score, rel_importance FROM simple_translation")
    for word, translations, score, importance in rows:
        translations = clean(translations).replace(" | ", ", ")
        name = word[:1].isupper() and translations == word  # un nom propre, le même en français
        if " " not in word and not name:
            words[word] = (translations, score, importance or 0)
    for word in [word for word in words if len(word) > 5 and word.endswith("ize")]:
        british = word[:-2] + "se"  # realise comme realize, bien mieux traduit
        if british not in words or words[british][1] < words[word][1]:
            words[british] = words[word]
    words.pop("i", None)  # la lettre : elle cacherait « I » (je)
    return words


def read_forms(path):
    """La forme → ses mots de base, et leur rang : 0 pour un verbe (left → leave), 1 pour le reste (news → new) et les
    formes anciennes (art → be), DOUBTFUL pour une nature pas sûre (« chang V?: changed »). Les formes marquées
    ~ ! ? sont laissées."""
    forms = {form: {base: 0} for form, base in CONTRACTIONS.items()}
    for line in open(path, encoding="latin-1"):
        head, inflected = line.rstrip("\n").split(": ", 1)
        base, kind = head.split(" ")
        if kind.startswith("A") and "?" in inflected:
            continue  # « go » n'est pas un adjectif : goer, goest?
        for entry in re.split(r"[|,]", re.sub(r"\{[^}]*\}", "", inflected)):
            form, *level = entry.split()
            if re.search("[~!?]", form):
                continue
            if "?" in kind:
                rank = DOUBTFUL
            else:
                rank = 0 if kind == "V" and (not level or float(level[0]) < 2) else 1
            bases = forms.setdefault(form.rstrip("<").lower(), {})
            bases[base] = min(rank, bases.get(base, DOUBTFUL))
    return forms


def main():
    words, forms = read_words(sys.argv[1]), read_forms(sys.argv[2])
    entries = {}
    for form, bases in forms.items():
        known = {base: rank for base, rank in bases.items() if base in words}
        if known:
            entries[form] = known
    for word in sorted(words, key=str.isupper):  # les sigles à la fin : « IT » ne s'ajoute pas à « it »
        found = entries.setdefault(word.lower(), {})
        weak = words[word][1] <= WEAK_SCORE or word.isupper() or word in CONTRACTIONS
        if not found or not weak:
            found[word] = 0
    lines = []
    for key in sorted(entries, key=str.encode):
        ranks = entries[key]
        sure = [word for word in ranks if ranks[word] < DOUBTFUL]
        common = sorted(sure or ranks, key=lambda word: (ranks[word], -words[word][2], word))
        lines += [f"{key}\t{word}\t{words[word][0]}\n" for word in common[:MAX_WORDS]]
    OUTPUT.parent.mkdir(exist_ok=True)
    OUTPUT.write_text("".join(lines), encoding="utf-8")
    print(f"{OUTPUT} : {len(entries)} mots, {len(lines)} lignes, {OUTPUT.stat().st_size / 1e6:.1f} Mo")


main()
