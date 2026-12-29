# Upstream provenance

The native layer (`webos/`), `pigeons/messages.dart` and `lib/src/hole.dart` are forked from
https://github.com/lg-flutter-webos/plugins `packages/video_player_drm` at commit
`0afa85ed5003290fd37214a12c9b709964fef369` (2026-12-16).

Licence: BSD-3-Clause. Copyright (c) 2023 LG Electronics, Inc.; Copyright (c) 2013 The Flutter Authors.
The upstream notice is in `LICENSE-UPSTREAM`, word for word.

`lib/src/stream_audio.dart` is adapted from upstream pull request #13 (same licence).

The changes made after the fork are listed below by native file; CHANGELOG.md has those that users
notice. To merge later upstream changes, diff
`packages/video_player_drm` between the commit above and upstream `main`, apply, and update the commit here.

Native files changed for video quality, reload errors, seeks while loading and the maximum video size:
`webos_player.{h,cc}`, `video_player.{h,cc}`, `video_player_plugin.cc`,
`plugin_player_delegate.h`, and `messages.{h,cc}` regenerated from `pigeons/messages.dart`
(`maxVideoWidth`, `maxVideoHeight`).

Native files changed for the player limit and for resuming several players: `video_player_plugin.{h,cc}`
(one limit, `WebOSPlayer::kMaxSlots`; room is made before the player is created; loops over a copy of
`create_history_`).

Native files changed for the subtitle style and subtitle files: `webos_player.{h,cc}`, `video_player.{h,cc}`,
`video_player_plugin.{h,cc}` (`setSubtitleColor`, `FontSize`, `Position`, `Encoding`, `Source`; `setSubtitleEnable`,
`setSubtitleSync` and a refused `audio`, `text` or `externalText` track now report the failure), and
`messages.{h,cc}` regenerated from `pigeons/messages.dart` (`SubtitleStyleMessage`, `SubtitleSourceMessage`).

Native files changed for plugin teardown: `video_player_plugin.{h,cc}` (the queued call that destroys disposed
players is cancelled when the plugin is destroyed).

Native files changed for the unload confirmation: `webos_player.{h,cc}` (`unloadCompleted` or 3 s, loads that wait
for it or for a free slot, the slot is taken at the first load, events of an unloaded pipeline are dropped, no extra
`NDL_MediaUnload()` when a slot is reused, `errorCode` as text), `plugin_player_delegate.h` (`OnUnloadCompleted`,
`OnLoadFailed`), `video_player.{h,cc}` (`WhenUnloaded` replaces the 500 ms dispose timer), `video_player_plugin.{h,cc}`
(replies to `dispose` and `unload` wait; the destructor waits).

`webos/log.cc` and `webos/log.h` are not from upstream. Its two files carried a notice that calls them confidential
and proprietary to LG Electronics, which does not go with BSD-3-Clause. They were replaced by new ones, written from
what this plugin's code calls and from the PmLog header, under this package's own licence. When you merge upstream
changes, do not take these two files over.

Native files changed for what is logged (only the host of a URL): `video_player.cc`, `drm_manager.cc`, `webos_player.cc` and
`video_player_plugin.cc` (sizes instead of licence data, DRM challenges and the app's load option).

Native files changed for the start position: `video_player.{h,cc}`, `video_player_plugin.cc`, and `messages.{h,cc}`
regenerated from `pigeons/messages.dart` (`startPosition`).

Native files changed for live streams: `webos_player.{h,cc}` (a `sourceInfo` without a duration waits for
`loadCompleted`; `isLive`, `getPlayed`; error 61440 loads a live stream again, with a limit and a wait), `video_player.{h,cc}` (`live`, `seekable`,
`trickable`, `streamInfo`; no kept position; error -4 without a `sourceInfo`; no seek past the duration), `video_player_plugin.cc`, and `messages.{h,cc}` regenerated from
`pigeons/messages.dart` (`lowDelayMode`).

Native files changed for retries: `webos_player.{h,cc}` (`isNetworkError`), `video_player.{h,cc}` (a network error is
left to Dart as `networkError` when asked for; `GiveUp`), `video_player_plugin.cc` (`giveUp` on the aux channel), and
`messages.{h,cc}` regenerated from `pigeons/messages.dart` (`retryNetworkErrors`).

Native files changed for errors and recovery: `drm_manager.{h,cc}` (the challenge carries `textureId`; a licence that
does not come or is refused is error -5; late replies are dropped), `webos_player.{h,cc}` (error 61440 loads a video
again at its position; a later load overrides the app's own `transmission` start; strings in the load option are
escaped; code for events that never come is gone), `video_player.{h,cc}` (`OnRecover`; the size of the largest track
in `initialized`; the playing state when the system takes the pipeline of an app that is leaving),
`video_player_plugin.{h,cc}` (`IsLeaving`) and `plugin_player_delegate.h`.

Native files changed for the app's own load option: `webos_player.{h,cc}` (the `payload` is built as JSON; one that is
not valid or nested too deep is ignored with a warning) and `video_player_plugin.cc`.

Native files changed for a refused playback speed: `webos_player.{h,cc}` (error 701 does not end the player; the speed
before comes back, or 1.0 after several changes within 3 s), `plugin_player_delegate.h` and `video_player.{h,cc}`
(`OnSpeedRefused`), `video_player_plugin.cc` (`speed_failed`).

Native files changed for the event log: `log.{h,cc}` (`setVerboseLogging`, redaction of events and texts, long lines in
parts, `startLogForward` and `stopLogForward`), `webos_player.{h,cc}`, `video_player.cc` and `video_player_plugin.{h,cc}`
(`setVerboseLogging`; the lines go to Dart; the destructor calls `stopLogForward`).
