# Outrun brand

![Outrun](png/outrun-banner-720x320.png)

The mark is the stalker: a dark round head with two angry, glowing eyes,
rushing at you. The wordmark is OUTRUN in heavy italic caps with two speed
cuts through the lower letters, and the stalker's eyes glow inside the O. In
the app-store art the head eclipses a blood-red corona, its lower half cut by
stripes like an outrun sunset.

## Colors

| Name | Use | App-store art | Watch |
| --- | --- | --- | --- |
| Blood | the eyes, Outrun's accent | `#FF1F35` | `GColorRed` |
| Night | backgrounds | `#0B0204` | `GColorBlack` |
| Bone | the wordmark | `#FFFFFF` | `GColorWhite` |

On the watch, red is the Classic Slasher's color. The other stalkers bring
their own (Paranormal cyan, Zombie green, Alien yellow with orange eyes, Full
Moon gray with yellow eyes), and Settings > Accent can override it.

## Files

`build_brand.py` writes all of these. Don't edit them by hand:

| File | What |
| --- | --- |
| `png/outrun-icon-144.png`, `png/outrun-icon-80.png` | App-store large and small icons, from `outrun-icon.svg` |
| `png/outrun-banner-720x320.png` | App-store banner, from `outrun-banner.svg` |
| `outrun-wordmark.svg` | The wordmark alone, white with red eyes, on transparent |
| `../outrun/resources/images/menu_icon~bw.png` | 25×25 launcher icon, 1-bit (aplite, diorite, flint) |
| `../outrun/resources/images/menu_icon~color.png` | 25×25 launcher icon, antialiased (basalt, chalk, emery) |
| `../outrun/resources/images/wordmark.png` | Home-screen wordmark, 129×24, for 144 and 180 px screens |
| `../outrun/resources/images/wordmark~200w.png` | Home-screen wordmark, 174×32, for emery |

The launcher shows a watchapp's icon in greyscale on color watches and
inverts it on the selected row on black-and-white ones, so the icon is black
with the eyes cut out. `package.json` declares it twice under one name: a
1-bit copy for the black-and-white platforms (aplite needs `1Bit`) marked
`menuIcon`, and the default format for the color ones.

The watch draws the eyes in the wordmark's O itself, so they can blink and
take the stalker's color. `menu_window.c` places them where
`build_brand.py` prints them.

## Regenerating

```bash
python3 brand/build_brand.py          # write every file
python3 brand/build_brand.py --check  # exit 1 if any file is out of date
```

Needs Pillow and `rsvg-convert` (`brew install librsvg`). The banner's
tagline is set in the machine's fonts (Avenir Next Condensed on macOS), so
the banner PNG can differ on another machine.
