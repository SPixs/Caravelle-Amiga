"""voir.py : une page web en image, telle que le moteur de Caravelle pour les écrans en couleurs vraies la met en forme. Sur le PC, sans Amiga.

    python3 outils/voir.py ADRESSE IMAGE.png [--largeur 1280] [--hauteur 2000] [--garder DOSSIER]

ADRESSE : une adresse http(s), ou un fichier HTML. La page, ses feuilles de styles et ses images sont demandées avec l'identité de Caravelle, sans
exécuter de JavaScript ; `build/hote/rendu` (make rendu) et les polices (make polices) font le reste. --garder conserve ce qui a été reçu, pour
rejouer la page plus tard sans réseau : donner alors DOSSIER comme ADRESSE.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import html
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import urllib.request
from urllib.parse import quote, urljoin
import zlib

RACINE = Path(__file__).resolve().parents[1]
IDENTITE = "Caravelle/0.1 (AmigaOS; Rivage)"
MAXI = 4 << 20                                           # comme Caravelle : 4 Mio par image


def demander(adresse, champs=()):
    """Les octets et le type d'une adresse ; vides si elle ne répond pas."""
    adresse = quote(adresse.split("#")[0], safe=":/?&=%+,;@!$'()*~[]-._")
    demande = urllib.request.Request(adresse, headers={"User-Agent": IDENTITE, "Accept-Language": "fr,en;q=0.7", **dict(champs)})
    for attente in (3, 10, 0):                           # « trop de demandes » : attendre, puis redemander
        try:
            with urllib.request.urlopen(demande, timeout=30) as r:
                return r.read(MAXI + 1), r.headers.get("Content-Type", ""), r.url
        except (OSError, ValueError) as e:
            if getattr(e, "code", 0) == 429 and attente:
                time.sleep(attente)
                continue
            print(f"  sans réponse : {adresse[:100]} ({e})", file=sys.stderr)
            break
    return b"", "", adresse


def relever(adresse, d):
    """La page, ses feuilles (@import compris) et ses images, dans le dossier d."""
    cache = d / "cache"
    cache.mkdir(parents=True, exist_ok=True)
    if re.match(r"https?://", adresse):
        page, type_, adresse = demander(adresse)
        if not page:
            sys.exit(f"voir.py : {adresse} ne répond pas")
    else:
        page, type_, adresse = Path(adresse).read_bytes(), "text/html; charset=utf-8", Path(adresse).resolve().as_uri()
    (d / "page.html").write_bytes(page)
    (d / "page.type").write_text(type_ or "text/html")
    (d / "page.adresse").write_text(adresse)
    t = page.decode("utf-8", "replace")

    def attributs(balise, nom):
        for m in re.findall(rf"<(?:{balise})\b[^>]*>", t, re.I):
            v = re.search(rf"\s{nom}\s*=\s*(\"[^\"]*\"|'[^']*'|[^\s>]+)", m, re.I)
            if v:
                yield m, html.unescape(v[1].strip("\"'"))

    feuilles = [urljoin(adresse, h) for m, h in attributs("link", "href") if re.search(r"rel\s*=\s*[\"']?[^\"'>]*stylesheet", m, re.I)]
    images = {urljoin(adresse, s) for _, s in attributs("img", "src")}
    images |= {urljoin(adresse, h) for _, h in attributs("image|link", "href") if re.search(r"\.(png|svg|jpe?g|gif|webp)(\?|$)", h, re.I)}
    styles = [(adresse, s) for s in re.findall(r"<style\b[^>]*>(.*?)</style", t, re.S | re.I)]
    styles += [(adresse, html.unescape(s)) for s in re.findall(r"\sstyle=\"([^\"]*)\"", t)]
    index, vues = [], set()
    while feuilles and len(vues) < 64:
        u = feuilles.pop(0)
        if u in vues or not u.startswith("http"):
            continue
        vues.add(u)
        octets, _, _ = demander(u)
        nom = f"feuille-{len(index)}.css"
        (d / nom).write_bytes(octets)
        index.append(f"{u}\t{nom}\n")
        c = octets.decode("utf-8", "replace")
        styles.append((u, c))
        feuilles += [urljoin(u, x) for x in re.findall(r"@import\s+(?:url\()?[\"']?([^\"')\s;]+)", c)]
    (d / "feuilles.tsv").write_text("".join(index))
    for base, c in styles:
        images |= {urljoin(base, x) for x in re.findall(r"url\(\s*[\"']?([^\"')]+)", c) if not x.startswith("data:")}

    def image(u):
        u = u.split("#")[0]
        if not u.startswith("http"):
            return 0
        octets, _, _ = demander(u, (("Accept", "image/webp, image/jpeg, image/png, image/gif"), ("Referer", adresse)))
        if octets and len(octets) <= MAXI:
            (cache / re.sub(r"[^A-Za-z0-9.-]", "_", u)[:200]).write_bytes(octets)
        return len(octets)

    with ThreadPoolExecutor(3) as p:
        lues = [n for n in p.map(image, sorted(images)) if n]
    print(f"{len(page) // 1024} Kio de page, {len(index)} feuilles, {len(lues)} images")


def ecrire_png(ppm, png):
    octets = ppm.read_bytes()
    m = re.match(rb"P6\n(?:#[^\n]*\n)*(\d+) (\d+)\n255\n", octets)
    l, h = int(m[1]), int(m[2])
    pixels = octets[m.end():]
    lignes = b"".join(b"\0" + pixels[y * l * 3:(y + 1) * l * 3] for y in range(h))

    def bloc(nom, corps):
        return struct.pack(">I", len(corps)) + nom + corps + struct.pack(">I", zlib.crc32(nom + corps))

    png.write_bytes(b"\x89PNG\r\n\x1a\n" + bloc(b"IHDR", struct.pack(">IIBBBBB", l, h, 8, 2, 0, 0, 0)) + bloc(b"IDAT", zlib.compress(lignes, 6)) + bloc(b"IEND", b""))
    return l, h


def rendre(d, largeur, hauteur, image):
    rendu, polices = RACINE / "build/hote/rendu", RACINE / "build/polices"
    if not rendu.exists() or not (polices / "lisses").is_dir():
        sys.exit("voir.py : lancer d'abord « make rendu polices »")
    gabarit = (RACINE / "outils/voir/horizon.gabarit").read_text(encoding="latin-1")
    gabarit = re.sub(r"(?m)^GABARIT \d+", f"GABARIT {largeur}", gabarit)
    (d / "gabarit").write_text(gabarit + "MOTEUR 1 0 0 900\n", encoding="latin-1")
    commun = [rendu, "--horizon", "--gabarit", d / "gabarit", "--feuilles", d / "feuilles.tsv", "--adresse", (d / "page.adresse").read_text(),
              "--type", (d / "page.type").read_text()]
    env = dict(os.environ, RENDU_CACHE_IMAGES=str(d / "cache"), RENDU_LISSES=str(polices / "lisses"))
    description = subprocess.run([*commun, d / "page.html"], check=True, capture_output=True, env=env).stdout
    page = int(re.search(rb"(?m)^RESUME \d+ (\d+)", description)[1])
    hauteur = max(1, min(page, hauteur))
    vue = (RACINE / "outils/voir/horizon.vue").read_text(encoding="latin-1")
    (d / "vue").write_text(re.sub(r"(?m)^ZONE .*$", f"ZONE 0 0 {largeur} {hauteur} {hauteur}", vue), encoding="latin-1")
    ppm = d / "page.ppm"
    subprocess.run([*commun, "--polices", polices, "--couleurs-exactes", "--vue", d / "vue", "--peindre", ppm, d / "page.html"], check=True, env=env)
    l, h = ecrire_png(ppm, image)
    ppm.unlink()
    print(f"{image} : {l} × {h} pixels, sur une page de {page}")


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("adresse")
    a.add_argument("image", type=Path)
    a.add_argument("--largeur", type=int, default=1280)
    a.add_argument("--hauteur", type=int, default=2000)
    a.add_argument("--garder", type=Path)
    o = a.parse_args()
    if Path(o.adresse).is_dir():
        rendre(Path(o.adresse), o.largeur, o.hauteur, o.image)
        return
    d = o.garder or Path(tempfile.mkdtemp(prefix="caravelle-"))
    d.mkdir(parents=True, exist_ok=True)
    try:
        relever(o.adresse, d)
        rendre(d, o.largeur, o.hauteur, o.image)
    finally:
        if not o.garder:
            shutil.rmtree(d)


if __name__ == "__main__":
    main()
