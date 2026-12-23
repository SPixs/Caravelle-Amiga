"""Les tables de translittération de Caravelle (sonde S16) : translitteration.py > core/translitteration.h

Les polices de l'Amiga n'ont que le Latin-1. Ce programme écrit, pour core/caracteres.c :
  - LATIN_B (U+0180 à U+02AF, latin étendu B et alphabet phonétique) et LATIN_ADD (U+1E00 à U+1EFF) : chaque lettre latine ramenée à sa lettre de base
    (décomposition Unicode), avec le premier de ses accents que le Latin-1 sait porter (ế → ê, ệ → ê, ș → s) ;
    0 quand rien ne convient ;
  - GREC (U+0370 à U+03FF) et CYRILLIQUE (U+0400 à U+045F) : une translittération simple, écrite ici à la main
    (Ελληνικά → Elliniká, Русский → Russkij), 4 octets au plus ; chaîne vide quand rien ne convient.
Les tables dérivées dépendent de la version d'Unicode de Python ; elles sont rangées dans le dépôt.
"""
import sys
import unicodedata

# Lettres sans décomposition, ramenées à la main.
LATIN_MAIN = {
    0x0180: "b", 0x0181: "B", 0x0186: "O", 0x0189: "D", 0x018A: "D", 0x018E: "E", 0x018F: "E", 0x0190: "E",
    0x0191: "F", 0x0192: "f", 0x0193: "G", 0x0197: "I", 0x0198: "K", 0x0199: "k", 0x019A: "l", 0x019D: "N",
    0x019E: "n", 0x019F: "O", 0x01A4: "P", 0x01A5: "p", 0x01AB: "t", 0x01AC: "T", 0x01AD: "t", 0x01AE: "T",
    0x01B2: "V", 0x01B3: "Y", 0x01B4: "y", 0x01B5: "Z", 0x01B6: "z", 0x01DD: "e", 0x01E4: "G", 0x01E5: "g",
    0x0220: "N", 0x0221: "d", 0x0225: "z", 0x0234: "l", 0x0235: "n", 0x0236: "t", 0x0237: "j", 0x023A: "A",
    0x023B: "C", 0x023C: "c", 0x023D: "L", 0x023E: "T", 0x0243: "B", 0x0244: "U", 0x0246: "E", 0x0247: "e",
    0x0248: "J", 0x0249: "j", 0x024C: "R", 0x024D: "r", 0x024E: "Y", 0x024F: "y",
    # alphabet phonétique, dont le schwa de l'azéri (Azərbaycan)
    0x0250: "a", 0x0251: "a", 0x0252: "a", 0x0254: "o", 0x0259: "e", 0x025B: "e", 0x0261: "g", 0x0262: "G",
    0x0265: "h", 0x0268: "i", 0x026A: "I", 0x026F: "m", 0x0272: "n", 0x0275: "o", 0x0279: "r", 0x0280: "R",
    0x0283: "s", 0x0289: "u", 0x028A: "u", 0x028B: "v", 0x028C: "v", 0x028F: "Y", 0x0292: "z",
}

GREC = {
    "Α": "A", "Β": "V", "Γ": "G", "Δ": "D", "Ε": "E", "Ζ": "Z", "Η": "I", "Θ": "Th", "Ι": "I", "Κ": "K",
    "Λ": "L", "Μ": "M", "Ν": "N", "Ξ": "X", "Ο": "O", "Π": "P", "Ρ": "R", "Σ": "S", "Τ": "T", "Υ": "Y",
    "Φ": "F", "Χ": "Ch", "Ψ": "Ps", "Ω": "O",
    "α": "a", "β": "v", "γ": "g", "δ": "d", "ε": "e", "ζ": "z", "η": "i", "θ": "th", "ι": "i", "κ": "k",
    "λ": "l", "μ": "m", "ν": "n", "ξ": "x", "ο": "o", "π": "p", "ρ": "r", "σ": "s", "ς": "s", "τ": "t",
    "υ": "y", "φ": "f", "χ": "ch", "ψ": "ps", "ω": "o",
    "Ά": "Á", "Έ": "É", "Ή": "Í", "Ί": "Í", "Ό": "Ó", "Ύ": "Ý", "Ώ": "Ó", "Ϊ": "Ï", "Ϋ": "Y",
    "ά": "á", "έ": "é", "ή": "í", "ί": "í", "ό": "ó", "ύ": "ý", "ώ": "ó", "ϊ": "ï", "ϋ": "ÿ",
    "ΐ": "ï", "ΰ": "ÿ", "ϐ": "v", "ϑ": "th", "ϕ": "f", "ϖ": "p", "ϰ": "k", "ϱ": "r", "ϲ": "s", "ϳ": "j",
    "ϴ": "Th", "ϵ": "e", "Ϲ": "S",
}

CYRILLIQUE = {
    "А": "A", "Б": "B", "В": "V", "Г": "G", "Д": "D", "Е": "E", "Ж": "Zh", "З": "Z", "И": "I", "Й": "J",
    "К": "K", "Л": "L", "М": "M", "Н": "N", "О": "O", "П": "P", "Р": "R", "С": "S", "Т": "T", "У": "U",
    "Ф": "F", "Х": "Kh", "Ц": "Ts", "Ч": "Ch", "Ш": "Sh", "Щ": "Shch", "Ъ": "\"", "Ы": "Y", "Ь": "'", "Э": "E",
    "Ю": "Yu", "Я": "Ya",
    "а": "a", "б": "b", "в": "v", "г": "g", "д": "d", "е": "e", "ж": "zh", "з": "z", "и": "i", "й": "j",
    "к": "k", "л": "l", "м": "m", "н": "n", "о": "o", "п": "p", "р": "r", "с": "s", "т": "t", "у": "u",
    "ф": "f", "х": "kh", "ц": "ts", "ч": "ch", "ш": "sh", "щ": "shch", "ъ": "\"", "ы": "y", "ь": "'", "э": "e",
    "ю": "yu", "я": "ya",
    "Ѐ": "È", "Ё": "Ë", "Ђ": "Dj", "Ѓ": "Gj", "Є": "Ye", "Ѕ": "Dz", "І": "I", "Ї": "Yi", "Ј": "J", "Љ": "Lj",
    "Њ": "Nj", "Ћ": "C", "Ќ": "Kj", "Ѝ": "Ì", "Ў": "U", "Џ": "Dzh",
    "ѐ": "è", "ё": "ë", "ђ": "dj", "ѓ": "gj", "є": "ye", "ѕ": "dz", "і": "i", "ї": "yi", "ј": "j", "љ": "lj",
    "њ": "nj", "ћ": "c", "ќ": "kj", "ѝ": "ì", "ў": "u", "џ": "dzh",
}


def latin1(texte):
    octets = texte.encode("latin-1")
    assert len(octets) <= 4, texte
    return octets


def derivee(cp):
    if cp in LATIN_MAIN:
        return latin1(LATIN_MAIN[cp])
    ch = chr(cp)
    d = unicodedata.normalize("NFD", ch)
    if not d or not ("A" <= d[0] <= "Z" or "a" <= d[0] <= "z"):
        return b""
    for marque in d[1:]:              # le premier accent que le Latin-1 sait porter (ệ : le circonflexe)
        accentuee = unicodedata.normalize("NFC", d[0] + marque)
        if len(accentuee) == 1 and 0xC0 <= ord(accentuee) <= 0xFF:
            return latin1(accentuee)
    return latin1(d[0])


def c_chaine(octets):
    return '"' + "".join(chr(b) if 0x20 <= b < 0x7F and b not in (0x22, 0x5C) else f"\\{b:03o}" for b in octets) + '"'


def table_octets(nom, debut, fin):
    valeurs = []
    for cp in range(debut, fin + 1):
        o = derivee(cp)
        valeurs.append(o[0] if len(o) == 1 else 0)
    lignes = [", ".join(f"0x{v:02X}" for v in valeurs[i:i + 16]) for i in range(0, len(valeurs), 16)]
    return (f"/* U+{debut:04X} à U+{fin:04X} */\nstatic const unsigned char {nom}[{len(valeurs)}] = {{\n    "
            + ",\n    ".join(lignes) + "\n};\n")


def table_chaines(nom, debut, fin, carte):
    valeurs = [c_chaine(latin1(carte[chr(cp)])) if chr(cp) in carte else '""' for cp in range(debut, fin + 1)]
    lignes = [", ".join(valeurs[i:i + 12]) for i in range(0, len(valeurs), 12)]
    return (f"/* U+{debut:04X} à U+{fin:04X} */\nstatic const char *const {nom}[{len(valeurs)}] = {{\n    "
            + ",\n    ".join(lignes) + "\n};\n")


sys.stdout.write(
    f"/* translitteration.h : produit par outils/translitteration.py (Unicode {unicodedata.unidata_version} de Python) ;"
    " ne pas modifier à la main. */\n"
    "#ifndef TRANSLITTERATION_H\n#define TRANSLITTERATION_H\n"
    + table_octets("LATIN_B", 0x0180, 0x02AF)
    + table_octets("LATIN_ADD", 0x1E00, 0x1EFF)
    + table_chaines("GREC", 0x0370, 0x03FF, GREC)
    + table_chaines("CYRILLIQUE", 0x0400, 0x045F, CYRILLIQUE)
    + "#endif\n")
