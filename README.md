# 7-bit

A Pebble watchface that shows the time in digits built from ASCII characters, on
a solid red band. Each digit has a black outline around it. The band casts a
shadow, so it seems to float over the darker red behind it.

Above the band is the sky, with the current temperature and what it feels like:

- **By day** the sun, clouds, rain or snow, depending on the weather
- **By night** the moon in its current phase, behind the same clouds, rain or snow
- **Without any weather** only the moon, by day too

When the backlight turns on, the sky moves for two seconds: rain and snow fall,
the clouds drift and bob, the rays of the sun turn, the stars twinkle and a
light passes over the moon. `ANIMATION_MS` in `src/sky.c` sets how long.
In an emulator, `pebble emu-button click back` turns the backlight on, but
`pebble emu-tap` does not.

Below the band are five things without titles. Where each one is tells what it is:

|                  |               |                   |
| ---------------- | ------------- | ----------------- |
| next moonrise    |               | next moonset      |
|                  | **ascendant** |                   |
| ruler of the day |               | ruler of the hour |

- **The moon** rises on the left, in the east, and sets on the right. A time is white if
  it is today, and pink if it is tomorrow.
- **The ascendant**, in large letters, is the sign of the zodiac that is rising now.
- **The rulers** are the planets that rule the day, which starts at sunrise, and the
  planetary hour, a twelfth of the time from sunrise to sunset or from sunset to sunrise.

A dash means that something is not known, or that the moon does not rise or set today or
tomorrow. In polar day and night there are no planetary hours. Timeline Quick View takes
the place of all this while it is shown.

## Weather

The weather comes from the weather plugin that the user has chosen in the Pebble
phone app, for the first of their locations and in their unit. It needs version
2.0.0 or later of that app, and the `Location` permission.

`src/pkjs/weather.js` subscribes to the plugin and passes the weather on to the
watch, which keeps it for three hours after the phone last sent it.

## Sun, moon and signs

These come from a plugin that serves `astronomy/sun`, `astronomy/moon` and
`astrology/location`, such as Almanac, for the same place as the weather. `src/pkjs/astronomy.js` passes on:

- when the sun rises and sets next, which tells day from night, near the poles too
- when the moon rises and sets next
- the ascendant, the signs that rise after it in the next day, and when each ends
- the rulers of the day and the hour, and when that hour starts and ends
- the phase of the moon, and whether it is seen from the southern hemisphere, where
  it is upside down

The watch goes on from there when the phone is away. A moonrise or moonset that has
passed stays until the end of the day, and the phase of the moon is good for five days.
The ascendant and the rulers stay right for a day, and are dashes after that.

Without such a plugin all that is below the band is a dash, and the watch works out the phase
of the moon itself, to within a day, as seen from the northern hemisphere. Sunrise and
sunset then come from the weather plugin. If that does not have them either, night is
from 18:00 to 6:00.

## Settings

Open the watchface's settings in the Pebble phone app to choose the digit style:

- **Mosaic**: outlines of brackets and slashes, filled with dense symbols
- **Extruded**: block digits with a lit top edge and a shadow
- **Packed** (default): square digits filled with characters of every size
- **Stacked**: square digits of dense symbols that overlap, each with a thin
  outline

The hours follow the watch's 12h/24h setting.

The page is `src/pkjs/config.html`, which the build bundles as the `configPage` in
`package.json`. While it is open it talks to `src/pkjs/settings.js`, which asks the
watch for its settings and sends it each change as soon as it is made. If the watch is out of
reach, a change is kept on the phone until the watch has it. A Pebble app that is too
old for bundled pages shows a request to update it instead.

In an emulator, `pebble emu-app-config` opens the same page. The watchface has to be
running there.

The page shows a picture of each style, drawn from the data in `resources/digits`. It
holds a copy of that data. After a change to the digits or the styles, run this, or
add `--check` to only see whether the copy is up to date. It needs Node, to format the
page:

```sh
python3 tools/config_previews.py
```

## Artwork

The digits are drawn on the watch. Every minute it picks new characters for all
four, so the same digit rarely looks the same twice.

The files in `resources/digits`, one for each style and display, say where the
characters of a digit go and which ones may go in each place.
`tools/make_digits.py` writes them and describes their format. It needs Python
with Pillow. `tools/make_labels.py` writes the small text in
`resources/labels.bin`, and `tools/make_sky.py` does the same for the characters of the sky, in
`resources/sky`. After a change to them, run:

```sh
python3 tools/make_digits.py
python3 tools/config_previews.py
python3 tools/make_sky.py
python3 tools/make_labels.py
```

The scripts use the public domain X11 fonts and JetBrains Mono (SIL Open Font
License) in `tools/fonts`.

## Building & running

```sh
pebble build                          # build for all targetPlatforms
pebble install --emulator emery       # install on the emery emulator
pebble install --phone <ip>           # install to a paired phone
```

To try other weather in an emulator, put readings in a JSON file and start the
emulator with its path in `PYPKJS_PLUGIN_FIXTURES`. A change to the file shows at
once:

```json
{
    "weather/location": [
        {
            "instanceId": "home",
            "properties": {
                "temperature": {
                    "numericValue": { "value": -4, "unit": "°C" }
                },
                "condition_code": { "longText": { "text": "light_snow" } }
            }
        }
    ]
}
```

The emulator has no astronomy plugin of its own. Install one next to the watchface, and
say where the phone is:

```sh
pebble install --emulator emery path/to/almanac.pbw
pebble emu-set-location --emulator emery -- -33.87 151.21
```

## Releasing

The version in `package.json` follows [Semantic Versioning](https://semver.org) and is
worked out from the commit messages since the last release, which follow
[Conventional Commits](https://www.conventionalcommits.org):

- **Major**: a commit with `!` after its type, such as `feat!:`, or a
  `BREAKING CHANGE:` footer
- **Minor**: a `feat:` commit
- **Patch**: anything else

Commit your work first. Then run:

```sh
npm run release -- --dry-run          # show what it would do
npm run release                       # make the release
git push --follow-tags origin main
```

This builds the app, and stops if that fails. It then sets the version, adds the changes
to `CHANGELOG.md`, commits both and tags the commit, such as `v1.1.0`. To choose the
version yourself, use `npm run release -- --release-as 1.2.0`.

Do not use `--prerelease`: the Pebble SDK does not build versions such as `1.2.0-beta.1`.

The settings are in `.versionrc.json`.

## Formatting the C code

The C sources follow `.clang-format` in the repository root. Use `clang-format`
version 23, which `clang-format --version` shows. On a Mac, Homebrew installs it:

```sh
brew install clang-format
```

`uv tool install clang-format==23.1.8` installs it on any system. Then run:

```sh
clang-format src/sky.c | diff src/sky.c -    # show what it would change
clang-format -i src/sky.c                    # reformat a file in place
clang-format -i src/*.c src/*.h              # reformat the whole codebase
```

Other versions lay out some of the code differently with the same
`.clang-format`, among them version 21, which `xcrun clang-format` runs from
Xcode. A file last formatted with another version can therefore change in places
you didn't edit. Commit those changes on their own, apart from any other change.

## Target platforms

The watchface supports **emery** (Pebble Time 2) and **gabbro** (Pebble Round 2).
The files in `resources` are made for the size of their displays.

## Project layout

```
src/             C source for the watchapp
src/pkjs/        PebbleKit JS (phone-side) source: the settings page and the weather
worker_src/      Background worker source, if any
resources/       The character data of the digits, the sky and the small text
tools/           The scripts that write that data and its copy in the settings page, and
                 their fonts
package.json     Project metadata (UUID, platforms, resources, message keys)
.versionrc.json  What a release runs: the build and the formatting of the changelog
wscript          Build rules — usually no need to edit
```

## Documentation

Full SDK docs, tutorials, and API reference: <https://developer.repebble.com>

## License

The code is under the [MIT License](LICENSE). The fonts in `tools/fonts` are not part of
that, and have terms of their own:

- **JetBrains Mono** is under the SIL Open Font License 1.1, in
  `tools/fonts/JetBrainsMono-OFL.txt`
- **The X11 fonts**, `4x6.bdf`, `5x8.bdf` and `6x10.bdf`, are in the public domain. They
  come from the [Unicode fonts](https://www.cl.cam.ac.uk/~mgk25/ucs-fonts.html) that
  Markus Kuhn maintains
