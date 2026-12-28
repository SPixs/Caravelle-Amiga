"""scripts.py [--chrome] [PAGE…] : les petites pages de tests/scripts, exécutées par build/hote/scripts puis disposées par build/hote/rendu, contre ce que
Chrome en montre, au chargement et après chaque clic (tests/scripts/attendus.json, refait par --chrome, qui demande Chrome et Node)."""
import json, os, re, subprocess, sys, tempfile, threading, unicodedata
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
R = Path(__file__).resolve().parent.parent; P = R / "tests/scripts"; A = P / "attendus.json"; B = Path(os.environ.get("CARAVELLE_HOTE", R / "build/hote"))
CLICS = {"01-montrer": ["#b", "#b"], "02-menu": ["nav button", "nav button", "nav button", "nav li:nth-child(2) a"], "03-onglets": ["[data-onglet=deux]", "[data-onglet=trois]"],
         "04-accordeon": ["dt:nth-of-type(2) button", "dt button", "dt button"], "07-onclick": ["a", "[value=Encore]"], "26-tailles": ["#k"], "27-transitions": ["#k", "#k"], "08-liste": ["#f button", "#f button", ".retirer"],
         "11-formulaire": ["#f button", "#c", "#f button", "#c"], "15-cadre": ["cadre:b", "cadre:b"]}   # « cadre:ID » : dans la page du premier cadre
TYPES = {".json": "application/json", ".html": "text/html"}
GARDES = {"29-dessins": [b"-9-3.9-9-9.1z", b"2,24 0,16 2,8"]}   # la fin de longs tracés : les mots ne disent rien de ce qui se peint
IGNORES = {"Encore"}                                     # le texte d'un <input type=button>, que la référence ne compte pas
GABARIT = "CARAVELLE-MISE-EN-PAGE 1\nGABARIT 1702 21 1\nTAILLES 18 23 30 15 52 131 34\nINTERLIGNE 1\nLISSE 1\n" + "".join(f"CHASSE {k}" + " 8" * 256 + "\n" for k in range(32))
norme = lambda t: unicodedata.normalize("NFC", t)


class Muet(SimpleHTTPRequestHandler):
    extensions_map = {**SimpleHTTPRequestHandler.extensions_map, ".mjs": "text/javascript", ".html": "text/html; charset=utf-8"}
    def log_message(self, *a): pass


def mots(html, tmp):
    (tmp / "p.html").write_bytes(html)
    o = subprocess.run([B / "rendu", "--horizon", "--gabarit", tmp / "g.txt", "--type", "text/html; charset=utf-8", "--mots", tmp / "p.html"], capture_output=True).stdout.decode("utf-8", "replace")
    return [(norme(p[7]), int(p[1]) / 10, int(p[2]) / 10) for p in (l.split(" ", 7) for l in o.split("\n") if l.startswith("MOT "))]


def colles(l):
    """Des morceaux qui se touchent, un seul mot."""
    r = []
    for m in sorted(l, key=lambda m: (round(m[2] / 6), m[1])):
        r.append(m)
    return r


def main():
    refaire = "--chrome" in sys.argv; choix = [a for a in sys.argv[1:] if a[0] != "-"]; echecs = total = 0; attendus = json.loads(A.read_text()) if A.exists() else {}
    s = ThreadingHTTPServer(("127.0.0.1", 0), partial(Muet, directory=str(P))); threading.Thread(target=s.serve_forever, daemon=True).start(); base = f"http://127.0.0.1:{s.server_port}/"
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d); (tmp / "g.txt").write_text(GABARIT); (tmp / "i.tsv").write_text("".join(f"http://essai/{f.relative_to(P)}{q}\t{f}\t{TYPES.get(f.suffix, 'text/javascript')}\n" for f in P.rglob("*.*") for q in ("", "?nom=premier")))
        for f in sorted(P.glob("*.html")):
            n = f.stem; clics = CLICS.get(n, [])
            if choix and not any(c in n for c in choix): continue
            if refaire:
                subprocess.run(["node", os.environ["CARAVELLE_RELEVE"], base + f.name, n, tmp, "2000", *clics], check=True, stdout=subprocess.DEVNULL)
                attendus[n] = [[m[:3] for m in json.loads((tmp / f"c-{n}{k}.json").read_text())["mots"]] for k in [""] + [f"-{i + 1}" for i in range(len(clics))]]
            for k in range(len(clics) + 1):
                def executer(gestes): return subprocess.run([B / "scripts", "--adresse", "http://essai/" + f.name, "--index", tmp / "i.tsv", "--lisses", os.environ.get("RENDU_LISSES", R / "build/polices/lisses"), *gestes, f], capture_output=True)
                gestes = []; r = executer(gestes); numero = lambda c: re.search(rb'id="%s"[^>]* data-cvl="(\d+)"' % c[6:].encode(), r.stdout)[1].decode()
                if k: gestes = [x for c in clics[:k] for x in (("--clic", numero(c)) if c.startswith("cadre:") else ("--sur", c))]; r = executer(gestes)
                serre = executer(["--echange", "--serre", *gestes])   # la mémoire comptée : le code qui dort dans un fichier, le tas rangé avant chaque mesure ; rien ne doit changer
                bornes = [None]
                if k == len(clics):                      # une mémoire bornée, de plus en plus : la page peut y perdre ses scripts, rien ne doit s'arrêter net (S194)
                    haut = int(re.search(rb"borne : (\d+)", executer(["--echange", "--borne", "4000000", *gestes]).stderr)[1]); bornes = [p for p in (92, 80, 68, 55, 40) if executer(["--echange", "--borne", str(haut * p // 100), *gestes]).returncode not in (0, 1)]
                    if bornes: print("ÉCHEC", n, "arrêt net à", bornes, "% de sa mémoire")
                a, b = attendus[n][k], [m for m in mots(r.stdout, tmp) if m[0] not in IGNORES]; reste = list(b); faux = []
                for m in a:
                    c = [x for x in reste if x[0] == norme(m[0])]
                    x = min(c, key=lambda x: abs(x[1] - m[1]) + abs(x[2] - m[2]), default=None)
                    if x is None or abs(x[1] - m[1]) > 4 or abs(x[2] - m[2]) > 4: faux.append((m, x))
                    if x: reste.remove(x)
                perdus = [g for g in GARDES.get(n, []) if g not in r.stdout]
                if perdus: print("ÉCHEC", n, "tracés perdus :", perdus)
                ok = not faux and not reste and not perdus and "js :" not in r.stderr.decode() and serre.returncode == 0 and serre.stdout == r.stdout and bornes in ([], [None]); echecs += not ok; total += 1
                if not ok or "-v" in sys.argv: print(f"{'OK   ' if ok else 'ÉCHEC'} {n} {'au chargement' if not k else 'clic ' + str(k)} : {len(a)} mots" + ("" if ok else f" ; faux {faux[:4]} ; en trop {reste[:6]} ; {r.stderr.decode()[:300]}"))
    if refaire: A.write_text(json.dumps(attendus, ensure_ascii=False, separators=(",", ":")))
    print("scripts :", total, "états,", echecs, "échecs"); return echecs


sys.exit(main() > 0)
