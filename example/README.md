# astraplay_webos example

A list of streams (HLS, MP4, live, DRM, HDR), a player with a menu for the features of
[`astraplay_webos`](https://pub.dev/packages/astraplay_webos), and a video with ads. The code
starts in [`lib/main.dart`](https://github.com/astraplay-dev/astraplay_webos/blob/main/example/lib/main.dart).

## Run it

The controls come from [`astraplay`](https://pub.dev/packages/astraplay) and the ad breaks
from [`astraplay_vast`](https://pub.dev/packages/astraplay_vast). The example takes both from
folders next to this repository (`../../astraplay` and `../../astraplay_vast`):

```sh
git clone https://github.com/astraplay-dev/astraplay_webos
git clone https://github.com/astraplay-dev/astraplay
git clone https://github.com/astraplay-dev/astraplay_vast
cd astraplay_webos/example
flutter-webos run -d <device>
```

## In the player

- OK pauses and plays, Left and Right seek, Down shows the bar, Down again opens the
  menu, Back closes the menu and then the player.
- The menu has the quality, audio and subtitle tracks, subtitle style, delay and files,
  speed, "Jump to live" and the event log. "Open again with" opens the video again with a
  start position, retries, a maximum size or low delay mode.
- "Event log" prints the native log, with what the TV's player reports:
  [how to read it](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/logging.md).
- Every key goes to the log as a `[key]` line, with the time and whether the platform sent
  it as a press, a repeat or a release.

## Build options

| `--dart-define` | What it does |
|---|---|
| `OWN_URL=https://...` | Adds a stream of your own to the end of the list |
| `OWN_PAYLOAD={...}` | The TV's load option for it, as JSON |
| `SUBTITLE_URL=https://...` | Adds a subtitle file on a server; the menu has two of the app itself (`assets/`) |
| `VERBOSE_LOG=true` | Has the event log on from the start |

JSON is easier to pass in a file, with `--dart-define-from-file=own.json`.
[`tool/serve.py`](https://github.com/astraplay-dev/astraplay_webos/blob/main/example/tool/serve.py)
(in the repository) serves a stream of your own and prints what the TV asks for. It
ignores `Range` headers and always sends whole files.

## Video with ads

`lib/ad_host.dart` plays ad breaks with `video_player`; copy it into your app.
`lib/ads_page.dart` uses it, and `lib/ads_vmap.dart` has the breaks. No ad server is
involved, and the beacons are only logged, as `[ads]` lines. The list has it three times:
with the content's player released during an ad, with it kept, and starting in the middle.

The streams belong to others and can go away. `lib/main.dart` names the source of each.
