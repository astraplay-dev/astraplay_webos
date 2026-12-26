# Video quality

The stock `video_player` API lists and selects renditions:

```dart
final List<VideoTrack> qualities = await controller.getVideoTracks();
if (qualities.isNotEmpty) await controller.selectVideoTrack(qualities.first);
await controller.selectVideoTrack(null); // adaptive again
final WebosVideoRendition? now = WebosVideoPlayer.currentRendition(controller);
debugPrint('playing ${now?.height}p');
```

- A field the platform did not report (`height`, `bitrate`, ...) is null.
- `isSelected` marks the track the app chose. The platform does not confirm a switch; if
  it refuses one, `selectVideoTrack` fails and the earlier choice stays.
- LG documents no "adaptive" track, so `null` loads the stream again at the current
  position. Playback is interrupted. If the stream cannot be loaded again, the call fails.
- `currentRendition` is the last report from the platform and can be stale: LG promises
  one before playback starts, not on every adaptive switch.

## Limit the quality

To limit the quality adaptive streaming may pick, set a maximum size before creating the
controller:

```dart
WebosVideoPlayer.configureSource(
  url,
  const WebosSourceOptions(maxVideoSize: Size(1280, 720)),
);
```

It uses the `adaptiveStreaming` option (`maxWidth`, `maxHeight`) that LG documents for the
web `mediaOption`; LG's native guide says that the native load option is the same.
Without it the platform's own limit applies, which LG documents as 1920 x 1080.

Give it in the same `configureSource` call as the other
[source options](source-options.md).
