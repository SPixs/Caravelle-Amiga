# Caravelle

**A web browser for the Amiga**: 68020, AmigaOS 3.0, no FPU needed. It opens today's websites over HTTPS, reads their CSS and shows their pictures. On a fast
machine with a graphics card, it also runs their JavaScript.

*[Version française](README.md)*

**Do you have another old machine?** The core of Caravelle is portable C that depends on nothing: see [Porting Caravelle to another machine](docs/PORTER.md) (in French), with a complete
example, [`outils/porter.c`](outils/porter.c), and notes for the 68k Macintosh.

![OpenStreetMap in Caravelle, on a Workbench with a graphics card](docs/images/openstreetmap.png)

## What it does

- **HTTPS** (TLS 1.2) and HTTP, redirects, cookies, persistent connections.
- **Everyday use**: tabs, bookmarks, history, search in the page, downloads, copy and paste.
- **Accounts**: forms sent with POST, hidden passwords, cookies kept from one session to the next when the site allows it.
- **HTML and CSS**: external sheets, selectors, variables, columns, tables, grids, forms.
- **Pictures**: JPEG, PNG, GIF, WebP and simple SVG, dithered to the colours of the screen.
- **Web fonts**: TTF, WOFF and WOFF 2, variable fonts included, on the screen of a graphics card.
- **JavaScript**, on a fast machine with a graphics card: menus, tabs, carousels, content loaded later.
- **Caches** in memory and on disk: a page seen before opens faster.
- **Search**: words typed in the address bar go to DuckDuckGo.
- **Pages on a disk**, without any network: HTML with its styles and pictures, texts, the contents of a drawer (Ctrl-O, or `Work:Docs/page.html`).
- **Bounded memory**: a page that is too large is cut, and says so. It does not take the machine down.
- English and French.

What it does not do: video; sending files; sites that ask you to prove you are not a robot. Without a graphics card, or on a slow machine, no JavaScript either.

## Two engines: read this before you try it

1. **The tree engine** runs on the screens of a graphics card (Picasso96 or CyberGraphX) with 16 bits or more: PiStorm, THEA1200, RTG cards. It follows Chrome, to the pixel on
   most pages. It needs about 7 MiB of free Fast RAM at 1280 × 720, and a fast processor. With 16 MiB free it also runs scripts; 64 MiB in all are enough for almost every
   site we tried, and with 128 the heaviest are faster.
2. **The streaming engine** runs everywhere else: AGA or ECS screens, 256 colours or fewer, little memory. It shows the page while it arrives, and it simplifies: at most four
   text sizes, no shadows, no absolute positions. It is made for a 28 MHz 68020.
   On a real A1200 (Blizzard 1220/4 card, 28 MHz, 4 MiB), reading Wikipedia's French article on the Amiga from the disk takes 10 seconds, and the home page of AmigaFrance 3.

The first one, on a 1024 × 720 Workbench with a graphics card:

![Wikipedia's Amiga page by the tree engine](docs/images/wikipedia.png)

The second one, on a 16-colour Workbench without a graphics card:

![Aminet by the streaming engine](docs/images/aminet-workbench.png)

## Try it on an Amiga

You need a 68020 or better, AmigaOS 3.0, 4 MiB of Fast RAM, a TCP/IP stack (`bsdsocket.library` 4) and a clock set to the right time.

1. Get the archive from the [releases](https://github.com/SPixs/Caravelle-Amiga/releases) and unpack it.
2. Copy the `Caravelle` drawer wherever you like, with everything in it, over an older version if you have one: bookmarks and settings stay.
3. Open it and double-click the icon. Nothing goes to `LIBS:`: `rivagehttp.library`, which does the networking, is in the drawer.

Main keys: Ctrl-L for the address bar, Ctrl-O to open a page from a disk (no network needed), Tab then Return to follow a link, Space to scroll, I to load all the pictures of a page, Alt + Left to go back, Esc to stop or quit. The full
[guide](docs/fr/Caravelle.md) is in French. Caravelle is developed in an emulator and tried on a 28 MHz A1200: **reports from other real machines matter a lot.**

## Try it on a PC, without an Amiga

On Linux, with a C compiler, Python 3, Pillow, FreeType and the DejaVu and Liberation fonts (Debian or Ubuntu:
`apt install gcc make python3-pil libfreetype6 fonts-dejavu fonts-liberation`):

```bash
make rendu polices
python3 outils/voir.py https://en.wikipedia.org/wiki/Amiga amiga.png
```

`amiga.png` shows the page as the tree engine lays it out.

## Build

On the PC, the tests of the core: `make test`; those of the scripts: `make test-scripts`.

For the Amiga you need `m68k-amigaos-gcc` and the NDK 3.2 headers. The Docker image of the toolchain used for development has everything except Pillow, which only
`make paquet` needs:

```bash
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/caravelle" -w /caravelle stefanreinauer/amiga-gcc:gcc-v16.2 make amiga
```

`make paquet` then puts Caravelle, `Caravelle.js` (the program that runs the scripts), their fonts, catalogue and icon in `build/paquet/Caravelle/`. `rivagehttp.library` is not built here: it comes with the release archive, and
its interface is in [kit/rivagehttp.h](kit/rivagehttp.h). The code that makes its HTTPS connections fast (key exchange, signatures, AES) is in [https/](https/LISEZMOI.md) (in French), with an example for other machines.

The code is described in [docs/CODE.md](docs/CODE.md), in French, like the names and comments. Issues and pull requests in English are welcome.

## Known problems

- Scripts still spoil a few pages: `SetEnv CaravelleScripts 0` turns them off.
- Icons taken from an external SVG file (`<use href="file.svg#name">`) are missing, as on some forums.
- An SVG drawing whose colours come from a style sheet (`.red { fill: red }`) may be missing or stay black.

## Licence

Caravelle is free software under the **GNU GPL version 3** ([LICENSE](LICENSE)), without any warranty. As an additional permission under section 7, you may use it and
distribute it together with `rivagehttp.library`, whose source code is only published in part, in `https/`. Third-party material keeps its own licence:
[LICENCES-TIERCES.md](LICENCES-TIERCES.md).

The screenshots show pages from OpenStreetMap (map © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright)), Wikipedia (text under
[CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/), photograph by Bill Bertram under CC BY-SA 2.5) and Aminet. Amiga is a trademark of its owner; this project is not
affiliated with them.
