# Mute

The platform has no volume control, so `setVolume(0)` mutes through the media server over
Luna. Give the package a Luna bridge once, for example LG's `webos_service_bridge` (not a
dependency of this package):

```dart
WebosVideoPlayer.lunaCall = (String uri, Map<String, dynamic> payload) =>
    callLuna(uri, payload); // your wrapper around the Luna bridge
await controller.setVolume(0); // mute; 1.0 is audible again
```

Only 0.0 and 1.0 exist: any other value fails with a `PlatformException`. So does
`setVolume(0)` without a bridge. On a player that is not muted, `setVolume(1)` always works.
