# Audio and subtitle tracks

## Audio tracks

Audio tracks use the stock `video_player` API. Ids are the platform's track indexes (as
strings). `isSelected` marks the last track you chose and the platform accepted. Before
that no track is marked, because the platform does not say which one it plays:

```dart
if (controller.isAudioTrackSupportAvailable()) {
  final List<VideoAudioTrack> tracks = await controller.getAudioTracks();
  if (tracks.length > 1) await controller.selectAudioTrack(tracks[1].id);
}
```

If the platform refuses a track, `selectAudioTrack` fails with a `PlatformException`, and
the track it accepted before is used after a [reload](reloads.md).

## Subtitle tracks

Subtitles go through `WebosVideoPlayer`:

```dart
final List<WebosMediaTrack> subs = WebosVideoPlayer.subtitleTracks(controller);
if (subs.isNotEmpty) {
  await WebosVideoPlayer.selectSubtitleTrack(controller, subs.first.index);
  await WebosVideoPlayer.setSubtitleEnabled(controller, true);
  await WebosVideoPlayer.setSubtitleSync(controller, const Duration(milliseconds: 250));
}
```

`subtitleTracks` lists what the player found at initialization, so call it after
`initialize()`. A positive `setSubtitleSync` offset delays the subtitles.

`WebosMediaTrack` has the `index` to select it by, and the `language` and `trackId` as the
stream reports them, or empty.

For subtitle files and the look of the text see [Subtitle files and style](subtitles.md).
