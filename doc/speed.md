# Playback speed

Do not rely on a speed other than 1.0. LG's sources disagree: the "webOS NDK API Reference
Guide" (p. 33) documents 0.1 to 15.9, and LG's page "Streaming Protocol and DRM" says that
other speeds than 1.0 are not supported.

```dart
final double before = controller.value.playbackSpeed;
try {
  await controller.setPlaybackSpeed(1.5);
} on PlatformException {
  await controller.setPlaybackSpeed(before);
}
```

- If the TV refuses the speed, the call fails with a `PlatformException` (`speed_failed`).
  The player goes on, and the last speed the TV took is the one used after a
  [reload](reloads.md).
- Set the old speed again after a failure, as above. The stock controller keeps the refused
  one in `value.playbackSpeed` and sends it with every `play()`, which then fails too,
  although the video plays.
- On a paused video the stock controller sends the speed only with the next `play()`, so a
  refusal fails that call.
- The TV can also take the speed and report error 701 later. No call fails then: it is
  logged, and the package goes back to the speed before. LG documents no sign that a speed
  was taken, and the error does not say which one it is about. So if the speed was changed
  more than once within 3 s, the package goes to 1.0; at 1.0 it ignores the error.
- `value.playbackSpeed` still shows the refused speed then, so the stock controller sends
  that one again with the next `play()`, also when the app comes back from Home. If the TV
  refuses it again after that reload, the video plays at 1.0, not at the speed before.
  Setting a speed that works ends this.
