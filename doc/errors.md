# Errors

An error before the video is ready fails `controller.initialize()`. Any error, also one
while the video plays, sets `controller.value.hasError`, and `value.errorDescription` is
the code, a space and a text. The player is gone then: dispose the controller and make a
new one to try again. Listen to the controller, as the [player page](player-page.md) does,
or the app shows a black screen.

| Code | Meaning |
|---|---|
| -1 | `num of pipelines`: a 6th player was opened, and this one was the oldest |
| -2 | No window for the video, for example on the return to the app |
| -3 | The TV refused to load the video |
| -4 | The TV loaded the video but told nothing about it for 5 s |
| -5 | No licence: the `licenseCallback` failed or returned nothing, or the TV refused the licence |
| 100, 102, 104 | The TV could not load or play the video |
| 200, 201 | The audio or video codec is not supported |
| 202, 203, 204 | The media was not found, has no audio or video, or cannot be read |
| 300, 301 | Network error, unsecured Wi-Fi |
| 400 to 403 | The HLS server answered 302, 404, 503 or 504 |
| 500, 506 | DRM error, wrong DRM type |
| 601, 602, 61456 | The TV has no decoder left for this video |
| 1000 | The TV's player died |
| 40000 | Error of the streaming protocol |
| 61440 | Playing error, after 3 more loads did not help |

The negative codes are this package's own. The others are LG's and come as they are; the
list has those that LG's plugin names, and a TV can send more. Three are not reported: 600
(another app took the decoder; the video goes on when it is back on the screen), 700 (a
seek failed) and 701 (the TV refused a [playback speed](speed.md)).

## Calls that the TV refuses

They fail with a `PlatformException` and leave the player alone. Its `code` is:

| Code | Call |
|---|---|
| `select_failed` | selecting a track |
| `speed_failed` | [`setPlaybackSpeed`](speed.md) |
| `subtitle_failed` | [subtitle settings](subtitles.md) |
| `reload_failed` | `selectVideoTrack(null)`, `seekToLiveEdge` |
| `unsupported`, `invalid`, `mute_failed` | [`setVolume`](mute.md) |

## Retry after a network error

By default every player error reaches the controller at once. To load the stream again after
a network error instead, set `WebosSourceOptions(retry: WebosRetryPolicy(maxAttempts: 3))`.

- Attempts wait 2, 4, 8 ... seconds (up to a minute); set `delay` for another start.
  Meanwhile the controller is buffering, and `initialize()` stays pending.
- Playback goes on at the last position ([live streams](live.md) have none). When the
  attempts run out, the controller gets the error. The count starts over once a load has
  played for 10 seconds without a seek.
- Only the player's network error (300) and HLS server errors (HTTP 302, 404, 503, 504) are
  retried. DRM, codec, media-not-found and all other errors are reported at once.
- Leaving the app or disposing the player ends the attempts. Returning to the app loads the
  stream anyway.

## Playing error 61440

This error is handled apart from `retry`, also without it: the package loads the stream
again at once, then after 2 and 4 seconds, and then reports the error. A video goes on where
it was, or where a seek made meanwhile wants it; a live stream where the TV starts it. That
count starts over after 10 seconds of playback, and only then: hiding the app, pressing play
again and `seekToLiveEdge` do not restart it. The two counts do not add to each other.

To see what the TV reported, turn on the [event log](logging.md).
