# DRM

DRM settings belong to a URL. Give them with the other
[source options](source-options.md), before `initialize()`.

With your own licence request:

```dart
WebosVideoPlayer.configureSource(
  url,
  WebosSourceOptions(
    drm: WebosDrmConfig(
      scheme: WebosDrmScheme.widevine,
      licenseCallback: (Uint8List challenge) => fetchLicense(challenge),
    ),
  ),
);
```

`fetchLicense` is yours: it receives the CDM challenge and returns the licence bytes.
Alternatively give `licenseServerUrl`, and the platform calls the server directly:

```dart
WebosVideoPlayer.configureSource(
  url,
  const WebosSourceOptions(
    drm: WebosDrmConfig(
      scheme: WebosDrmScheme.playReady,
      licenseServerUrl: 'https://licence.example.com/playready',
    ),
  ),
);
```

`WebosDrmConfig`:

| Name | Type | Default | Meaning |
|---|---|---|---|
| `scheme` | `WebosDrmScheme` | required | `widevine`, `playReady`, or `none` for clear content |
| `licenseServerUrl` | `String?` | `null` | Licence server that the platform calls directly |
| `licenseCallback` | `WebosLicenseCallback?` | `null` | Your own licence request, used instead of `licenseServerUrl` |

- Playback waits for the licence; the rest of the app does not.
- If the callback fails or returns no bytes, or the TV refuses the licence, the player
  fails with [error -5](errors.md) and the text of the failure.
- Each player's own callback is asked, so several DRM players can be open. This
  package does not promise that two protected streams play at the same time.
