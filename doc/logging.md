# Event log

```dart
WebosVideoPlayer.verboseLogging = true;
```

This prints the package's native log with `debugPrint`, each line starting with
`[astraplay_webos]`, and with every event of the TV's player in it, also for videos that are
open already. It is off by default. Set it before the first `initialize()` to see
everything.

## Lines to look for

| Line | Meaning |
|---|---|
| `event[slot]: {"sourceInfo": ...}` | What the TV found in the stream: duration, tracks, `seekable` |
| `event[slot]: {"loadCompleted": ...}` | The stream has loaded |
| `event[slot]: {"unloadCompleted": ...}` | The pipeline is released |
| `event[slot]: drmEncrypted, ...` | A DRM challenge, by size only |
| `onError(code, ...` | An [error](errors.md) of the TV's player |
| `OnError(<player>,<code>,<text>): left to Dart` | A network error that [`retry`](errors.md#retry-after-a-network-error) handles |
| `unloadCompleted, N ms after NDL_MediaUnload() returned` | How long the release took |
| `no unloadCompleted in time` | The TV sent no event for 3 s, so the package went on without it |
| `no mediaId seen` | The TV named no media id for this load |

The number in `event[slot]` is the pipeline. A long event comes in parts,
`event[slot] 1/2: ...`.

## Where the lines are

- The console of `flutter-webos run -d <device>` follows the app's own log file, which has
  what Dart prints. One
  [report](https://github.com/lg-flutter-webos/flutter-webos/issues/8), about an app that
  never got a window, says that this file was missing in profile and release mode; if it is,
  use `--debug`.
- The same lines are in the TV's own log (PmLog), tagged `astraplay_webos`. While the event
  log is off, the events are there at debug level. LG's "webOS Native App Developer Guide"
  names `ares-log` for reading it; version 3.2.6 of the command line tools answers that the
  command is not supported for the profile `tv`.
- If more lines come than can be printed, a line says how many were dropped.

## What is left out

Licence data and your own load option are never logged, and URLs only up to the host. An
error text of the TV is logged up to its first URL.
