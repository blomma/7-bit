# ascii

A Pebble watchface that shows the time in digits built from ASCII characters, on
a solid red band. Each digit has a black outline around it. The band casts a
shadow, so it seems to float over the darker red behind it. On watches without
color the band is white and what is behind it gray.

## Settings

Open the watchface's settings in the Pebble phone app to choose the digit style:

- **Mosaic**: outlines of brackets and slashes, filled with dense symbols
- **Extruded**: block digits with a lit top edge and a shadow
- **Packed** (default): square digits filled with characters of every size
- **Stacked**: square digits of dense symbols that overlap, each with a thin
  outline

In an emulator, `pebble emu-app-config` opens the same page. The hours follow the
watch's 12h/24h setting.

## Artwork

The digits are drawn on the watch. Every minute it picks new characters for all
four, so the same digit rarely looks the same twice.

The files in `resources/digits`, one for each style and display, say where the
characters of a digit go and which ones may go in each place.
`tools/make_digits.py` writes them and describes their format. It needs Python
with Pillow. After a change to it, run:

```sh
python3 tools/make_digits.py
```

The script uses the public domain X11 fonts and JetBrains Mono (SIL Open Font
License) in `tools/fonts`.

## Building & running

```sh
pebble build                          # build for all targetPlatforms
pebble install --emulator emery       # install on the emery emulator
pebble install --phone <ip>           # install to a paired phone
```

## Target platforms

`targetPlatforms` in `package.json` controls which watches you build for. The
modern Pebble hardware is **emery** (Pebble Time 2), **gabbro** (Pebble Round
2), and **flint** (Pebble 2 Duo); the original Pebble platforms (aplite,
basalt, chalk, diorite) are included by default for backwards compatibility.

With `"flexible": true` beside it, `any` builds one binary for every display,
round and rectangular, in colour and in black and white, so the app also fills
the display of watches newer than the SDK. Lay out from the window bounds rather
than from a display size, use `PBL_IF_ROUND_ELSE()` and `COLOR_FALLBACK()` in
code that runs rather than `#if defined(PBL_ROUND)`, and ask
`platform_has_feature()` for what a watch has. An entry such as `rect~color`
narrows the binary down to those displays. Run `pebble doctor` to find what ties
the source to one display.

## Project layout

```
src/c/           C source for the watchapp
src/pkjs/        PebbleKit JS (phone-side) source: the settings page
worker_src/c/    Background worker source, if any
resources/       The character data of the digits
tools/           The script that writes that data, and its fonts
package.json     Project metadata (UUID, platforms, resources, message keys)
wscript          Build rules — usually no need to edit
```

## Documentation

Full SDK docs, tutorials, and API reference: <https://developer.repebble.com>
