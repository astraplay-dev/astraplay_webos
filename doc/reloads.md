# Home, return and other reloads

The stream is loaded again:

- when the user leaves the app and returns;
- after a network error, if [`retry`](errors.md#retry-after-a-network-error) is set;
- after [error 61440](errors.md#playing-error-61440);
- when [`selectVideoTrack(null)`](quality.md) or
  [`seekToLiveEdge`](live.md#seeking-and-reloads) is called.

These are kept: the position (not of a [live stream](live.md)), the playing or paused
state, the playback speed, mute, and the chosen audio, subtitle and video tracks with the
subtitle settings.

What the app sets while the stream is loading is applied once it has loaded.
