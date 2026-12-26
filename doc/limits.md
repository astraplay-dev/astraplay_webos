# Limits

## Players

- At most 5 players at once (the platform pipeline limit). Creating a 6th disposes the
  oldest, whose controller gets an error. The new one starts to load when the TV has
  released the old pipeline, at most 3 s later.
- `dispose()` completes when the TV has released the pipeline, at most 3 s after the unload.
  You need not wait for it before opening another player. It always takes the 3 s when the
  TV's event does not surely belong to this player, for example on a TV that uses a media id
  again. After a video that was closed before the TV named it, and whose event was lost,
  closes can stay that slow while videos are closed less than 30 s apart.

## Sound

Volume is 0.0 or 1.0 only; muting needs `WebosVideoPlayer.lunaCall`. See [Mute](mute.md).

## HTTP headers and protected links

- No custom HTTP headers. The controller's `httpHeaders` are not sent to the server; only
  its `payload` entry is used, as [the TV's load option](source-options.md#your-own-load-option).
  LG documents no header, cookie, user agent or referrer field in that option.
- For a protected link, put a token in the URL. Under the URL rules the segments of an HLS
  stream do not take the query of its playlist, so the server has to write the token into
  every URI.

## Playback

- Live streams: no seeking, only a jump to where the TV starts the stream. See
  [Live streams](live.md).
- Playback speed: LG's two sources disagree on whether a TV can play at another speed than
  1.0, so do not rely on it. See [Playback speed](speed.md).
- No preloading. LG's NDK declares a preload call but documents neither when it is done nor
  how it relates to a later load.

## Platform

The native embedder on webOS TV 26 Re:New or later only, with `"transparent": true` in
`appinfo.json`.
