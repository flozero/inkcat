"""forget.py table.pkl nouvelle.pkl part : garde les mesures d'une table, avec moins de poids (d'autres conditions)."""
import pickle, sys, learn
t = pickle.load(open(sys.argv[1], "rb")); part = float(sys.argv[3])
t.tried = {k: (a * part, c * part) for k, (a, c) in t.tried.items()}; t.log = []
pickle.dump(t, open(sys.argv[2], "wb"))
