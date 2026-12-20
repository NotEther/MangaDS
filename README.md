# MangaDS

A CBZ manga reader for the **Nintendo 3DS family** with custom firmware. Made for the New 3DS XL, with experimental support for older models.

MangaDS reads `.cbz` files straight from the SD card, uses both screens as one tall page, and turns into a small book when you hold the console sideways.

> **Early release.** This is a small pet project and my first software for the 3DS. It has only been tested on my own New 3DS XL, so I'm looking forward to your feedback: [open an issue](https://github.com/NotEther/MangaDS/issues) and say which console you have. Keep a backup of your books.

## Install

You need a console with custom firmware and [FBI](https://www.gamebrew.org/wiki/FBI_3DS).

| Console | Support |
|---|---|
| New 3DS, New 3DS XL, New 2DS XL | Supported; tested on a New 3DS XL |
| 3DS, 3DS XL, 2DS | Experimental; pages load more slowly |

**With a QR code:** open FBI, choose **Remote Install > Scan QR Code**, and scan this:

<img src="qr.png" width="260" alt="QR code linking to MangaDS.cia">

**By hand:** download [MangaDS.cia](https://github.com/NotEther/MangaDS/releases/latest/download/MangaDS.cia), copy it to the SD card and install it with FBI.

To update, install the new version over the old one. Your books and reading progress stay in place.

## Add manga

Put your books in the `manga` folder on the SD card. MangaDS creates it on first launch.

```
/manga/
    Some Series/
        Volume 01.cbz
        Volume 02.cbz
    Some One-Shot.cbz
```

Pages can be JPEG, PNG or WebP. CBR, PDF, EPUB and DRM-protected books are not supported. No manga is included.

## Views

| View | What it does |
|---|---|
| **Big page** | One page across both screens |
| **Book** | Console held sideways, one page per screen |
| **Panels** | One panel at a time on top, with the whole page below |
| **Scroll** | All pages joined into one long strip, for webtoons and other long-strip comics |

Books whose pages are long strips open in Scroll view by themselves.

## Bubble lens

Text too small? **Hold the stylus on a speech bubble** and it appears enlarged on the top screen. Slide to another bubble to switch, and let go to return to the page.

- Works in every view. In panel view the whole page is on the touch screen, so every bubble is within reach.
- Where no bubble outline is found, it works as a plain magnifier.
- If a bubble is too tall for the screen, the view follows the stylus.

## Modes

MangaDS detects the console and picks a mode by itself. To change it, open **Settings > Mode** and choose Auto, Standard or Performance.

| | Standard | Performance |
|---|---|---|
| **Picked automatically on** | New 3DS, New 3DS XL, New 2DS XL | 3DS, 3DS XL, 2DS |
| **Page and panel animations** | Yes | No, changes are instant |
| **Panel view detail** | 800 px wide | 640 px wide |
| **800 px top screen** | Optional | Off |

The original 2DS cannot show 800 px in either mode.

## Controls

| Button | While reading |
|---|---|
| D-pad left / right | Turn the page, or move between panels |
| D-pad up / down | Move the page; in Scroll view, scroll fast |
| Circle Pad, stylus drag | Move the page in any direction; a quick flick keeps scrolling |
| Stylus hold | Enlarge the bubble under it |
| A | Next page or panel |
| L / R | Previous / next page; in Scroll view, the start of a page |
| X | Change zoom |
| Y | Switch view |
| SELECT | Big page: centre the page horizontally. Panels: switch between the page centre and the panel. Book: shift page pairing |
| START | Menu, with page details and settings |
| B | Back to the library |

In the library, **A** opens, **X** shows options, **Y** marks books, **SELECT** creates a folder and **START** opens settings. Everything there also works by touch.

## Features

- Scroll view for webtoons and other long strips
- Bubble lens: enlarges the speech bubble under the stylus
- Library with covers, folders and reading progress
- Right-to-left or left-to-right reading
- Dark and light themes
- Menu music and sound effects with separate volumes
- **Make smaller:** shrinks books on the console to save space, with six levels and custom settings

Example sizes for one 62 MB, 280-page volume:

| Level | Size |
|---|---|
| No quality loss | no gain on this volume |
| Sharp | 53 MB |
| Good | 38 MB |
| Balanced | 28 MB |
| Small | 20 MB |
| Tiny | 12 MB |

Originals are kept unless you choose to replace them.

## Troubleshooting

- **"Page is too big for this console":** older models have less memory. Use a version of the book with smaller pages.
- **"Not enough free memory for this page":** other software is using part of the console's memory, such as a plugin loader. Restart the console or turn that software off.
- **Slow pages on an older model:** use **Make smaller** on the book, or shrink it on a New 3DS model first.
- **No sound:** the console needs `/3ds/dspfirm.cdc`. It can be dumped with [DSP1](https://github.com/zoogie/DSP1).
- **A book does not open:** check that it is a real `.cbz` (ZIP) file, not a renamed `.cbr`.

## Build from source

You need Docker. The image contains the 3DS toolchain and libraries, so nothing else has to be installed. The first build takes longer because it downloads and prepares them.

On Windows:

```powershell
powershell -ExecutionPolicy Bypass -File tools/build.ps1
```

On Linux or macOS:

```sh
docker build -t mangads-build tools
docker run --rm -v "$PWD:/work" -w /work mangads-build bash -c "make -j4 && bash tools/make_cia.sh"
```

Both create `MangaDS.cia` for the HOME Menu and `MangaDS.3dsx` for the Homebrew Launcher.

To run the PC tests (Python with Pillow is needed for the sample books):

```sh
python tests/make_samples.py samples
docker run --rm -v "$PWD:/work" -w /work mangads-build bash tests/run.sh samples shots
```

| Folder | Contents |
|---|---|
| `source/core` | Books, images, scaling and panel detection; no 3DS code |
| `source/ui` | Screens and drawing; no 3DS code |
| `source` | Background loading, saved data, sound and the 3DS entry point |
| `tests` | PC tests |
| `tools` | Build image, packaging, and font and artwork scripts |

## Use of AI

AI was used to assist in the development of this program. Every change made by AI was manually checked and moderated by me.

## Licence

The code is under the [MIT licence](LICENSE). Fonts and libraries keep their own licences.

## Credits

Built with devkitARM, libctru, libjpeg-turbo, libpng, zlib and libwebp. Fonts: Reggae One, PT Serif and PT Sans Narrow. Their licences are in [THIRD-PARTY.txt](THIRD-PARTY.txt).

MangaDS is an unofficial homebrew project and is not affiliated with Nintendo.
