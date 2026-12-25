# Caravelle

**A web browser for the Amiga**: 68020, AmigaOS 3.0, no FPU needed. It opens today's websites over HTTPS, reads their CSS and shows their pictures. On a fast
machine with a graphics card, it also runs their JavaScript.

*[Version française](README.md)*

**Do you have another old machine?** The core of Caravelle is portable C that depends on nothing: see [Porting Caravelle to another machine](docs/PORTER.md) (in French), with a complete
example, [`outils/porter.c`](outils/porter.c), and notes for the 68k Macintosh.

![Aminet in Caravelle, on a 16-colour Workbench](docs/images/aminet-workbench.png)

## What it does

- **HTTPS** (TLS 1.2) and HTTP, redirects, cookies, persistent connections.
- **HTML and CSS**: external sheets, selectors, variables, columns, tables, grids, forms.
- **Pictures**: JPEG, PNG, GIF, WebP and simple SVG, dithered to the colours of the screen.
- **Web fonts**: TTF, WOFF and WOFF 2, on the screen of a graphics card.
- **JavaScript**, on a fast machine with a graphics card: menus, tabs, carousels, content loaded later.
- **Caches** in memory and on disk: a page seen before opens faster.
- **Search**: words typed in the address bar go to DuckDuckGo.
- **Bounded memory**: a page that is too large is cut, and says so. It does not take the machine down.
- English and French.

What it does not do: video; forms sent with POST, hence no logging in and no webmail; downloads; bookmarks. Without a graphics card, or on a slow machine, no JavaScript either.

## Two engines: read this before you try it

1. **The tree engine** runs on the screens of a graphics card (Picasso96 or CyberGraphX) with 16 bits or more: PiStorm, THEA1200, RTG cards. It follows Chrome, to the pixel on
   most pages. It needs about 7 MiB of free Fast RAM at 1280 × 720, and a fast processor. With 16 MiB free it also runs scripts; 64 MiB in all are enough for almost every
   site we tried, 128 for the heaviest.
2. **The streaming engine** runs everywhere else: AGA or ECS screens, 256 colours or fewer, little memory. It shows the page while it arrives, and it simplifies: three text
   sizes, margins rounded to whole lines.

You can also see the first one at work on a PC. This is Wikipedia's French page about the Amiga, computed by the code in this repository:

![Wikipedia's Amiga page by the tree engine](docs/images/wikipedia-moteur.png)

## Try it on an Amiga

You need a 68020 or better, AmigaOS 3.0, 4 MiB of Fast RAM, a TCP/IP stack (`bsdsocket.library` 4) and a clock set to the right time.

1. Get the archive from the [releases](https://github.com/SPixs/Caravelle-Amiga/releases) and unpack it.
2. Copy `Libs/rivagehttp.library` to `LIBS:`. It does the networking.
3. Copy the `Caravelle` drawer wherever you like, open it and double-click the icon.

The archive is version 0.1: **it has neither JavaScript nor the tree engine on an ordinary Workbench yet**. To get them, build this repository (see below) and keep the
`rivagehttp.library` of the archive.

Main keys: Ctrl-L for the address bar, Ctrl-O to open a page from a disk (no network needed), Tab then Return to follow a link, Space to scroll, I to load the large pictures, Alt + Left to go back, Esc to stop or quit. The full
[guide](docs/fr/Caravelle.md) is in French. Caravelle was developed in an emulator: **reports from real machines matter a lot.**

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
its interface is in [kit/rivagehttp.h](kit/rivagehttp.h). The code that makes its HTTPS connections fast is in [https/](https/LISEZMOI.md) (in French), with an example for other machines.

The code is described in [docs/CODE.md](docs/CODE.md), in French, like the names and comments. Issues and pull requests in English are welcome.

## Known problems

- The Amiga's clock is taken for Universal Time. East of Greenwich, a short-lived cookie looks expired, and the forums protected by Anubis (English Amiga Board, Hall of Light)
  refuse the page. Until this is fixed, set the clock to Universal Time to read them.
- Scripts spoil a few pages: `SetEnv CaravelleScripts 0` turns them off.

## Licence

Caravelle is free software under the **GNU GPL version 3** ([LICENSE](LICENSE)), without any warranty. As an additional permission under section 7, you may use it and
distribute it together with `rivagehttp.library`, whose source code is only published in part, in `https/`. Third-party material keeps its own licence:
[LICENCES-TIERCES.md](LICENCES-TIERCES.md).

The screenshots show pages from Wikipedia (text under [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/)) and Aminet. Amiga is a trademark of its owner; this
project is not affiliated with them.
