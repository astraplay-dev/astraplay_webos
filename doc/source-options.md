# Source options

`WebosVideoPlayer.configureSource(url, WebosSourceOptions(...))` attaches options to a URL.
Call it before `controller.initialize()`. The README has the
[table of all options](https://github.com/astraplay-dev/astraplay_webos#source-options).

- The options are used once, by the next controller with this URL that is initialized. To
  open the video again, give them again.
- A second `configureSource` for the same URL before that replaces the first one with
  everything in it. Put all options into one call.
- A maximum size below 1 x 1, a negative start position or delay, and fewer than one
  attempt throw an `ArgumentError`.

| Option | Details |
|---|---|
| `drm` | [DRM](drm.md) |
| `maxVideoSize` | [Limit the quality](quality.md#limit-the-quality) |
| `startPosition` | [Start position](#start-position) |
| `retry` | [Retry after a network error](errors.md#retry-after-a-network-error) |
| `lowDelayMode` | [Low delay mode](live.md#low-delay-mode) |

## Start position

With `WebosSourceOptions(startPosition: Duration(minutes: 12))` the first load starts
there, without playing the beginning first.

It uses the `playTime.start` option that LG documents for the web `mediaOption`; LG's
native guide says that the native load option is the same.

- When the user leaves the app and returns, playback goes on at the current position.
- Do not set it for a [live stream](live.md).

## Your own load option

The controller's `httpHeaders` are not sent to the server. One entry, `payload`, is used:
its value is the TV's load option as JSON, for what this package has no option for.

- A `payload` without an `option` object keeps its other fields and gets the package's own
  `option`, with DRM.
- An `option` of your own takes the place of the package's. The app id and the window are
  added to it, and `startPosition` and `maxVideoSize` unless it has a `transmission` or an
  `adaptiveStreaming` object.
- `lowDelayMode` has no effect if you pass a `payload`.
- If your `option` has a `transmission` start, a later load replaces that start with the
  current position. A reload at position 0, and every reload of a live stream, sends your
  start again.
- A `payload` that is not a JSON object, or that is nested deeper than about 127 levels, is
  ignored with a warning in the log. The warning does not show the text.
- LG documents no header, cookie, user agent or referrer field in this option. For a
  protected link see [Limits](limits.md).
