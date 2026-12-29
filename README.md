<img src="https://raw.githubusercontent.com/astraplay-dev/astraplay_webos/assets/0.1.0/logo.png" width="240" alt="AstraPlay">

# astraplay_webos

Unofficial. Not affiliated with or endorsed by LG Electronics. webOS is a trademark of LG Electronics.

A `video_player` backend that plays Flutter video through the hardware pipeline of
LG webOS TVs, with DRM, tracks and live streams; it is not a set of player controls,
and it does not run on other platforms or in the webOS web runtime.

[![pub version](https://img.shields.io/pub/v/astraplay_webos)](https://pub.dev/packages/astraplay_webos)
[![pub points](https://img.shields.io/pub/points/astraplay_webos)](https://pub.dev/packages/astraplay_webos/score)
[![CI](https://github.com/astraplay-dev/astraplay_webos/actions/workflows/ci.yml/badge.svg)](https://github.com/astraplay-dev/astraplay_webos/actions/workflows/ci.yml)
[![license: BSD-3-Clause](https://img.shields.io/badge/license-BSD--3--Clause-blue)](https://github.com/astraplay-dev/astraplay_webos/blob/main/LICENSE)

<img src="https://raw.githubusercontent.com/astraplay-dev/astraplay_webos/assets/0.1.0/architecture.png" width="960" alt="Diagram: your app calls VideoPlayerController from video_player; astraplay_webos passes the calls from Dart to C++ and on to the webOS media API. The video is on its own plane under the Flutter UI, which is see-through where the video is.">

## Install

Flutter does not add this package by itself, so add it next to `video_player`:

```sh
flutter pub add video_player astraplay_webos
```

```yaml
dependencies:
  video_player: ^2.14.0
  astraplay_webos: ^0.1.0
```

The package registers itself as the webOS implementation of `video_player`. There is
nothing to call at startup.

## Requirements

- webOS TV 26 Re:New or later, with the native `flutter-webos` embedder. Older TVs and
  the web runtime are not supported.
- Flutter 3.44 or later (Dart 3.12).
- To build: LG's [flutter-webos](https://github.com/lg-flutter-webos/flutter-webos) SDK
  and the webOS NDK it asks for. Follow the installation steps there.

## Quick start

**1. Create or open an app with a `webos/` folder.**

```sh
flutter-webos create --platforms webos my_app
```

**2. Set two values in `webos/meta/appinfo.json`.**

```json
{
  "transparent": true,
  "disableBackHistoryAPI": true
}
```

| Value | Why |
|---|---|
| `transparent` | The video is on a plane behind Flutter's surface, and Flutter punches a hole through it. Without this the video is hidden. |
| `disableBackHistoryAPI` | Without this the Back key never reaches the app. |

**3. Play a video with plain `video_player` code.**

```dart
import 'package:flutter/material.dart';
import 'package:video_player/video_player.dart';

final controller = VideoPlayerController.networkUrl(
  Uri.parse('https://test-streams.mux.dev/x36xhzz/x36xhzz.m3u8'),
);

void main() {
  runApp(
    MaterialApp(
      home: Scaffold(
        backgroundColor: Colors.transparent, // The video is behind it.
        body: VideoPlayer(controller), // Fills the screen.
      ),
    ),
  );
  controller.initialize().then((_) => controller.play());
}
```

**4. Build it, or run it on a TV.**

```sh
flutter-webos build webos --release
flutter-webos run -d <device>
```

A real page also keeps the aspect ratio, shows errors, handles Back and disposes the
controller: copy the one in
[A player page](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/player-page.md).
The [example app](https://github.com/astraplay-dev/astraplay_webos/tree/main/example)
has HLS, MP4, live and DRM streams, and a menu for the features below.

## Features

`controller` is the stock `VideoPlayerController`. What `video_player` has no call for is
in `WebosVideoPlayer`.

| Feature | API to use | Note |
|---|---|---|
| Play, pause, seek, loop | `controller` | HLS, DASH and MP4 in the example. [Differences](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/player-page.md#what-the-stock-controller-does-differently) from other platforms |
| [DRM](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/drm.md) | `WebosSourceOptions(drm:)` | Widevine and PlayReady, with a licence server URL or your own callback |
| [Audio tracks](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/tracks.md) | `controller.getAudioTracks()`, `selectAudioTrack()` | Stock `video_player` API |
| [Subtitle tracks](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/tracks.md#subtitle-tracks) | `subtitleTracks()`, `selectSubtitleTrack()`, `setSubtitleEnabled()`, `setSubtitleSync()` | Drawn by the TV |
| [Subtitle files](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/subtitles.md) | `setSubtitleSource()`, `selectExternalSubtitle()` | LG's guide shows an SMI file and does not list the supported formats |
| [Subtitle style](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/subtitles.md#style) | `setSubtitleStyle()` | Five colours, five sizes, eight positions, encoding |
| [Video quality](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/quality.md) | `controller.getVideoTracks()`, `selectVideoTrack()`, `currentRendition()` | `null` is adaptive again |
| [Quality limit](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/quality.md#limit-the-quality) | `WebosSourceOptions(maxVideoSize:)` | For adaptive streaming |
| [Playback speed](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/speed.md) | `controller.setPlaybackSpeed()` | LG's sources disagree on speeds other than 1.0: handle a refusal |
| [Start position](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/source-options.md#start-position) | `WebosSourceOptions(startPosition:)` | Does not play the beginning first |
| [Live streams](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/live.md) | `isLive()`, `isSeekable()`, `duration()`, `seekToLiveEdge()` | No seeking to a position |
| [Low delay](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/live.md#low-delay-mode) | `WebosSourceOptions(lowDelayMode:)` | LG does not document what it does |
| [Retry](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/errors.md#retry-after-a-network-error) | `WebosSourceOptions(retry:)` | After network and HLS server errors, with a growing wait |
| [Errors](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/errors.md) | `controller.value.errorDescription` | Starts with a code |
| [Home and return](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/reloads.md) | nothing to call | Position, tracks, subtitles, speed and mute are kept |
| [Mute](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/mute.md) | `controller.setVolume(0)` | Needs a Luna bridge; there are no levels between 0 and 1 |
| [Event log](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/logging.md) | `WebosVideoPlayer.verboseLogging` | Shows what the TV's player reports, without licence data |
| [Ads](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/ads.md) | [`astraplay_vast`](https://pub.dev/packages/astraplay_vast) | Not part of this package; the example connects the two |
| [Limits](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/limits.md) | | 5 players at once, no custom HTTP headers, no preloading |

## Use the webOS features

In an app that also runs on other platforms, ask `WebosVideoPlayer.isActive` first:

```dart
if (WebosVideoPlayer.isActive) {
  await WebosVideoPlayer.setSubtitleEnabled(controller, true);
}
```

- Everything that takes a controller needs it initialized and not disposed, else it
  fails with a `StateError`. Settings and `seekToLiveEdge` also need a player that has
  not failed.
- When `isActive` is false, `configureSource`, `lunaCall` and `verboseLogging` do
  nothing, getters answer null, false or an empty list, and the rest fails with an
  `UnsupportedError`.

## Source options

DRM, the start position, retries, a maximum size and low delay mode belong to a URL.
Give them before `initialize()`, **all in one call**:

```dart
if (WebosVideoPlayer.isActive) {
  // One call with everything: a second one would replace it.
  WebosVideoPlayer.configureSource(
    url,
    WebosSourceOptions(
      drm: WebosDrmConfig(
        scheme: WebosDrmScheme.widevine,
        licenseCallback: (Uint8List challenge) => fetchLicense(challenge),
      ),
      startPosition: const Duration(minutes: 12),
      retry: const WebosRetryPolicy(maxAttempts: 3),
    ),
  );
}
final controller = VideoPlayerController.networkUrl(Uri.parse(url));
await controller.initialize();
```

`WebosSourceOptions`:

| Name | Type | Default | Meaning |
|---|---|---|---|
| `drm` | `WebosDrmConfig?` | `null` | [DRM settings](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/drm.md); null for clear content |
| `maxVideoSize` | `Size?` | `null` | The largest size adaptive streaming may pick; null for the platform's limit, which LG documents as 1920 x 1080 |
| `startPosition` | `Duration?` | `null` | Where the first load starts; null for the beginning. Not for live streams |
| `retry` | `WebosRetryPolicy?` | `null` | Loads again after a network error; null reports every error at once |
| `lowDelayMode` | `bool` | `false` | Asks for less delay on a live stream |

`WebosRetryPolicy`:

| Name | Type | Default | Meaning |
|---|---|---|---|
| `maxAttempts` | `int` | required | Loads in a row, at least 1 |
| `delay` | `Duration` | 2 seconds | The wait before the first attempt. It doubles each time, up to a minute |

The options are used once, by the next controller with this URL that is initialized: give
them again to open the video again.
[More about source options](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/source-options.md),
including the TV's own load option.

## Add the controls

This package draws no controls. [`astraplay`](https://pub.dev/packages/astraplay) is an
overlay for the D-pad and the Magic Remote, with a settings menu, and it handles Back and
the other remote keys. It works with the same `VideoPlayerController`.

<a href="https://github.com/astraplay-dev/astraplay"><img src="https://raw.githubusercontent.com/astraplay-dev/astraplay/assets/0.1.0/hero.avif" width="720" alt="The astraplay controls over a film: a remote moves the focus through the progress bar and the buttons."></a>

The astraplay controls, recorded in a desktop browser.
Footage: [Sintel](https://durian.blender.org), © Blender Foundation, CC BY 3.0, cropped, cut and slowed down.

For live streams give it a handle of your own: see
[Live streams](https://github.com/astraplay-dev/astraplay_webos/blob/main/doc/live.md#with-astraplay).

## Relationship to LG's plugins

The native layer, the Pigeon contract and the hole-punch code are a fork of LG's
[`video_player_drm`](https://github.com/lg-flutter-webos/plugins/tree/main/packages/video_player_drm),
pinned in [`UPSTREAM.md`](https://github.com/astraplay-dev/astraplay_webos/blob/main/UPSTREAM.md).
Unlike LG's plugin, this package implements `video_player_platform_interface`, so the
stock `VideoPlayerController` works with DRM and tracks. It also fixes the dispose order,
the position after looping and the default volume; the list is in the
[changelog](https://github.com/astraplay-dev/astraplay_webos/blob/main/CHANGELOG.md).
It does not depend on LG's `webos_service_bridge` or `webos_navigation`; you inject those
yourself.

## Related packages

| Package | What it is |
|---|---|
| [`astraplay`](https://pub.dev/packages/astraplay) | TV player controls |
| [`astraplay_webos`](https://pub.dev/packages/astraplay_webos) | `video_player` backend for LG webOS TVs (this package) |
| [`astraplay_vast`](https://pub.dev/packages/astraplay_vast) | VAST and VMAP ads in pure Dart |

## Contributing

See [`CONTRIBUTING.md`](https://github.com/astraplay-dev/astraplay_webos/blob/main/CONTRIBUTING.md).

## Licence

BSD-3-Clause, see
[`LICENSE`](https://github.com/astraplay-dev/astraplay_webos/blob/main/LICENSE).
Parts come from LG Electronics and The Flutter Authors under the same licence. Their
original notice is in
[`LICENSE-UPSTREAM`](https://github.com/astraplay-dev/astraplay_webos/blob/main/LICENSE-UPSTREAM).
