# Ads

This package plays videos, not ad breaks. The example shows how to add them, with
[`astraplay_vast`](https://pub.dev/packages/astraplay_vast) for the VAST and VMAP side and
[`astraplay`](https://pub.dev/packages/astraplay) for the ad bar. Neither is a dependency of
this package.

- [`ad_host.dart`](https://github.com/astraplay-dev/astraplay_webos/blob/main/example/lib/ad_host.dart)
  connects `VideoPlayerController` to an `AdSession`. Copy it into your app.
- [`ads_page.dart`](https://github.com/astraplay-dev/astraplay_webos/blob/main/example/lib/ads_page.dart)
  is a page that uses it: the swap of the controls, seeks, Back, and Home during an ad.
- [`ads_vmap.dart`](https://github.com/astraplay-dev/astraplay_webos/blob/main/example/lib/ads_vmap.dart)
  has the breaks. Your app gets them from its ad server.

## One player or two

| `VideoAdHost(keepContent:)` | During a break | Afterwards |
|---|---|---|
| `false` (default) | The content's player is released, so there is one video at a time | It is made again at the old position |
| `true` | The content's player is paused and kept, which needs two videos at once | It plays on |

`keepContent: true` needs two decoders at once. LG does not document whether a TV has them.
It may refuse the second video ([601, 602](errors.md)) or take the first one's decoder (600,
which is not reported). Prefer `false`.

A swap between content and ad may take time, and the screen may flash. LG documents neither.

A released player also loses the viewer's tracks, subtitles, speed and mute; the host has a
comment where to set them again.
