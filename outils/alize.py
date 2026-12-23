"""Pack the Alizé status mark for the eight planes of the Crystal scratch bitmap."""
import sys
from pathlib import Path

# Fixed Rivage pens. Letters shade the white sail, digits the turquoise one.
PENS = {".": 64, "#": 2, "@": 7}
PENS.update((chr(ord("a") + i), 65 + i) for i in range(21))
PENS.update((str(i), 46 + i) for i in range(5))

CLASSIC = (
    "......gs.........",
    "....bo##..@2b....",
    "...ds###..@44d...",
    "..bru###..@444d..",
    "..jtu###..@4443..",
    "bbaa.........aabb",
    "couu###uuu###uuoc",
    "..c23333433332c..",
)

STUDIO = (
    "......aq.........",
    "......n#.........",
    ".....j##..@f.....",
    "....eu##..@4c....",
    "...aq###..@43a...",
    "...hu###..@441...",
    "...pu###..@443b..",
    "..ctu###..@4440..",
    "..htu###..@4442..",
    "..ltu###..@4443a.",
    ".................",
    "edcaa.......aacde",
    "h#####uutuu#####h",
    ".jtuu#######uutj.",
    "..f44444444444f..",
    "...e233333332e...",
)


def pack(name, rows, height):
    if len(rows) != height or any(len(row) != 17 for row in rows):
        raise ValueError(name)
    lines = [f"static const ULONG {name}[8][{height}] = {{"]
    for plane in range(8):
        words = [sum(1 << (31 - x) for x, ch in enumerate(row) if PENS[ch] & (1 << plane)) for row in rows]
        lines.append("    {" + ", ".join(f"0x{word:08x}" for word in words) + "},")
    return "\n".join(lines + ["};\n"])


if __name__ == "__main__":
    Path(sys.argv[1]).write_text(pack("alize_classic", CLASSIC, 8) + pack("alize_studio", STUDIO, 16))
