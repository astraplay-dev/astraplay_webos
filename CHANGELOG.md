## 0.1.1

### Changed

- The plugin no longer imports Flutter's Material library.
- `LICENSE` has the standard BSD-3-Clause text, so that tools recognise it. The
  licence itself is the same. The original notice of LG Electronics and The Flutter
  Authors is in `LICENSE-UPSTREAM`, and apps show it on their licence page.

## 0.1.0

First release: a `video_player` backend for LG webOS TVs, with a native C++ player.

### Added

- The stock `VideoPlayerController` plays through the TV's hardware pipeline.
- `WebosVideoPlayer`: the webOS features that `video_player` has no call for.
- DRM: Widevine and PlayReady, with a licence server URL or a licence callback.
- Audio tracks and video quality through the stock `video_player` API.
- Subtitle tracks, subtitle files, delay, colour, size, position and encoding.
- `WebosSourceOptions`: start position, maximum video size, low delay mode, and
  `WebosRetryPolicy` to load again after a network error.
- Live streams: `isLive`, `isSeekable`, `duration` and `seekToLiveEdge`.
- Playback speed; a speed that the TV refuses fails the call.
- Mute over a Luna bridge that your app provides.
- Position, tracks, subtitles, speed and mute are kept when the user leaves the
  app and returns.
- Errors reach `controller.value`, each with a code.
- `WebosVideoPlayer.verboseLogging`: the events of the TV's player, without
  licence data and with URLs cut after the host.

### Changed from LG's video_player_drm

The native layer is a fork; [`UPSTREAM.md`](https://github.com/astraplay-dev/astraplay_webos/blob/main/UPSTREAM.md)
has the commit and the changes by file.

- The video window is destroyed only after the pipeline is unloaded, or after
  3 s without an answer (upstream issue #4).
- Player errors reach Dart; `initialize()` no longer waits forever.
- The position is right after looping and after returning from Home (upstream
  PRs #7 and #8).
- `setVolume(1)` no longer fails, and `setVolume(0)` mutes over a Luna bridge
  (upstream PRs #5 and #13).
- Tracks, speed and subtitle settings are applied again after every reload.
- At most 5 players; a 6th replaces the oldest one instead of failing.
- The log no longer contains licence data or full URLs.
