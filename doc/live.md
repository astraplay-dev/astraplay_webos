# Live streams

```dart
if (WebosVideoPlayer.isLive(controller)) {
  debugPrint('live, seekable: ${WebosVideoPlayer.isSeekable(controller)}');
  await WebosVideoPlayer.seekToLiveEdge(controller); // Loads the stream again.
} else {
  debugPrint('duration: ${WebosVideoPlayer.duration(controller)}');
}
```

LG does not document how a live stream shows itself. This is what the package does.

## What counts as live

- A stream is live if the TV has told no duration when it finishes loading. Before that the
  package waits, because a normal video can be without a duration for a moment. LG documents
  that this information comes before the end of loading. A live stream for which the TV does
  report a duration cannot be told from a normal video and is treated as one, also after a
  reload.
- The other way round, media for which the TV tells no duration counts as live although it
  is not (this may hit some TS or audio files). It then starts from the beginning after
  Home, is not looped and cannot seek.
- `isSeekable` is what the TV says; null if it says nothing.

## Duration

- `controller.value.duration` is `WebosVideoPlayer.liveDuration` (100 years) on a live
  stream. The stock controller counts a video as completed when its position reaches the
  duration, so zero or a negative value would show every live stream as completed.
- Do not show `controller.value.duration` when it equals `liveDuration`. Use
  `WebosVideoPlayer.duration(controller)`: null while live or unknown, else the real one.
  The controller takes a duration only once, so its own stays 100 years when an ended live
  stream gets a real duration.

## Seeking and reloads

- `controller.seekTo` does nothing on a live stream: LG documents no event that tells which
  positions are still there.
- `seekToLiveEdge` loads the stream again, because there is no known target to seek to. It
  buffers briefly and keeps the playing or paused state and everything the app chose. It
  joins where the TV starts a live stream; LG does not document how far that is behind the
  live edge. It fails with a `StateError` if the stream is not live.
- Every [reload](reloads.md) (returning to the app, choosing automatic quality, a retry
  after a network error) starts without a position: the TV decides where a live stream
  begins. LG does not document where that is. Meanwhile `position` is 0.
- A paused live stream goes on where the TV decides.
- Do not set `startPosition` for a live stream. The first load would send it, because the
  package does not know yet that the stream is live.

## The end

Looping is ignored: when a live stream ends, the controller is completed, and its position
becomes `liveDuration`. Playing again loads the stream again. If the stream then has a
duration, a rewind must start from `WebosVideoPlayer.duration(controller)`, not from that
position: a seek past the real end goes to the end.

## With astraplay

[`astraplay`](https://pub.dev/packages/astraplay) reads a zero duration as unknown or live.
Give it a handle that translates duration and position, not its `VideoControllerHandle`:
copy `WebosPlaybackHandle` from the
[example](https://github.com/astraplay-dev/astraplay_webos/blob/main/example/lib/main.dart).

## Low delay mode

`WebosSourceOptions(lowDelayMode: true)` sets the load option `lowDelayMode`. LG's own
plugin knows it, but LG does not document what it does. It has no effect if the app passes
its own load option in the [`payload` header](source-options.md#your-own-load-option).
