# Native tests

These tests run the plugin's real C++ code on a normal Linux computer. LG's
media library, the Flutter embedder and webOS's log and JSON libraries are
replaced by the small stand-ins in `stub/` and `fake_ndl.h`. They show
what the plugin does with the calls and events that LG's guide describes.

```sh
webos/test/run.sh                     # everything, with ASan+UBSan and with TSan
webos/test/run.sh -s address unload   # one sanitizer, one test
webos/test/run.sh -c HEAD~1 clock     # the native code of another commit
SEQUENCES=55000 webos/test/run.sh -s address clock   # more random sequences
```

It needs `clang++`, `pkg-config` and GLib with its headers (on Ubuntu `clang`,
`pkg-config`, `libglib2.0-dev`), and no LG SDK. Output goes to
`build/native-test`; set `BUILD_DIR` for another place.

| Test | What it covers |
|---|---|
| `teardown` | the plugin is destroyed while a disposed player is still queued |
| `player` | load options, size, position, and the playing state over Home |
| `payload` | the app's own load option: valid JSON, whose fields win |
| `speed` | a playback speed the platform refuses, at once or by error 701 |
| `settings` | subtitle style and files |
| `start` | start position |
| `retry` | network errors that are left to Dart |
| `live` | live streams, and error 61440 for live and normal videos |
| `drm` | the licence callback: which player, failures, late replies |
| `log` | what the log shows of URLs, licences and the app's options |
| `forward` | the lines that Dart gets with verbose logging: which, how many, and none after the plugin |
| `unload` | windows, slots and loads wait for the unload |
| `ids` | whose `unloadCompleted` it is |
| `clock` | the same over 30 s, and random sequences, on a fake clock |
| `race` | events from another thread, on a TV that behaves and on one that does not |

The random sequences of `clock` find no window released early. That holds only
inside their model of a TV:

- an event comes late by at most 29.9 s after `NDL_MediaUnload()`;
- a sequence has 14 closes, and no event is of a pipeline older than the 16 ids
  that a slot remembers;
- every pipeline has a new id and every event carries it. Ids used again and
  events without an id are covered by the direct cases in `ids_test.cc` only.

`stub/flutter/encodable_value.h` is Flutter's own file (BSD-3-Clause). The other
stand-ins are written for these tests. Do not put LG's `NDL_media.h` here: its
notice does not allow it. The folder is left out of the published package.
