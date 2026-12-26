import 'package:flutter/services.dart' show PlatformException;
import 'package:video_player/video_player.dart' show VideoPlayerController;

import 'events.dart';
import 'platform.dart';
import 'source_options.dart';
import 'stream_audio.dart';
import 'subtitle_style.dart';
import 'tracks.dart';

/// webOS-only features for players created through the stock
/// `VideoPlayerController`.
///
/// Audio tracks need nothing from here: use `controller.getAudioTracks()` and
/// `controller.selectAudioTrack()`. Nor does video quality:
/// `controller.getVideoTracks()` and `controller.selectVideoTrack()`.
///
/// Everything that takes a controller needs it initialized and not disposed,
/// else it fails with a [StateError]. What changes something also needs a
/// player that has not failed.
///
/// On another platform than webOS ([isActive] is false) [configureSource],
/// [lunaCall] and [verboseLogging] do nothing, the getters return null, false or an empty list, and
/// what changes something fails with an [UnsupportedError].
abstract final class WebosVideoPlayer {
  static WebosVideoPlayerPlatform? get _p => WebosVideoPlayerPlatform.current;

  /// The one place that needs a controller's id, which `video_player` marks as
  /// for tests only.
  static int _id(VideoPlayerController controller) =>
      // ignore: invalid_use_of_visible_for_testing_member
      controller.playerId;

  static T _read<T>(
    VideoPlayerController controller,
    T elsewhere,
    T Function(WebosVideoPlayerPlatform p, int id) read,
  ) {
    final WebosVideoPlayerPlatform? p = _p;
    if (p == null) return elsewhere;
    final int id = _id(controller);
    p.checkReady(id);
    return read(p, id);
  }

  static Future<void> _act(
    VideoPlayerController controller,
    Future<void> Function(WebosVideoPlayerPlatform p, int id) act,
  ) async {
    final WebosVideoPlayerPlatform? p = _p;
    if (p == null) {
      throw UnsupportedError('astraplay_webos works on webOS only.');
    }
    final int id = _id(controller);
    p.checkReady(id, working: true);
    await act(p, id);
  }

  /// True when running on webOS with this plugin registered.
  static bool get isActive => _p != null;

  /// Luna bridge used for mute, for example `WebOSServiceBridge.callOneReply`
  /// from LG's `webos_service_bridge` plugin.
  static set lunaCall(LunaCall? call) => _p?.lunaCall = call;

  /// Whether the native log is printed with `debugPrint` too, with the TV's
  /// player events in it; false by default.
  ///
  /// For finding out what a TV sends. Set it at any time, also before the first
  /// player. It counts for all players. Each line starts with
  /// `[astraplay_webos]`; if more come than can be printed, a line says how
  /// many were dropped. In the TV's own log the events are at info level then,
  /// else at debug level. Licence data, DRM challenges and the
  /// app's own load option are never logged, and of a URL only the scheme, host
  /// and port. An error text of the TV is logged up to its first URL.
  static bool get verboseLogging => _p?.verboseLogging ?? false;
  static set verboseLogging(bool enabled) => _p?.verboseLogging = enabled;

  /// Attaches [options] (DRM, maximum video size, start position, retries,
  /// low delay) to [uri]. Call it before `controller.initialize()`.
  ///
  /// The options are used once: a second controller for the same URL needs
  /// another call. A second call before that replaces the first one with
  /// everything in it, so give all options in one call.
  static void configureSource(String uri, WebosSourceOptions options) =>
      _p?.sources.set(uri, options);

  /// Subtitle tracks reported when the player initialized.
  static List<WebosMediaTrack> subtitleTracks(
    VideoPlayerController controller,
  ) => _read(
    controller,
    const <WebosMediaTrack>[],
    (p, id) => p.subtitleTracks(id),
  );

  /// Selects embedded subtitle track [index] from [subtitleTracks].
  ///
  /// This and [selectExternalSubtitle] replace each other. Fails like
  /// [setSubtitleStyle].
  static Future<void> selectSubtitleTrack(
    VideoPlayerController controller,
    int index,
  ) => _act(controller, (p, id) => p.selectSubtitleTrack(id, index));

  /// Selects the subtitle file set with [setSubtitleSource].
  ///
  /// LG's guide names this kind of selection but does not say whether a file
  /// needs it to be shown. Try [setSubtitleSource] and [setSubtitleEnabled]
  /// alone first; if no text appears, call this too. The package never
  /// selects the file by itself.
  ///
  /// This and [selectSubtitleTrack] replace each other. [index] is the track in
  /// the file; LG does not document its numbering. After changing the file, you
  /// may have to call this again. After a reload the package sends the file
  /// first and then the selection. Fails like [setSubtitleStyle].
  static Future<void> selectExternalSubtitle(
    VideoPlayerController controller, {
    int index = 0,
  }) => _act(controller, (p, id) => p.selectExternalSubtitle(id, index: index));

  /// Shows or hides subtitles. Fails like [setSubtitleStyle].
  static Future<void> setSubtitleEnabled(
    VideoPlayerController controller,
    bool enabled,
  ) => _act(controller, (p, id) => p.setSubtitleEnabled(id, enabled));

  /// Shifts subtitles by [offset]; positive delays them. Fails like
  /// [setSubtitleStyle].
  static Future<void> setSubtitleSync(
    VideoPlayerController controller,
    Duration offset,
  ) => _act(controller, (p, id) => p.setSubtitleSync(id, offset));

  /// Changes how subtitles are drawn. A null field keeps what was set before.
  ///
  /// The style belongs to the player and is applied again after every reload.
  ///
  /// If the platform refuses a field the future fails with a
  /// [PlatformException]; the other fields are still applied. Of several
  /// refusals the first is thrown and the rest are logged. The package then
  /// remembers the earlier value and sends that one after a reload. What the TV
  /// shows until then is not documented.
  ///
  /// Until the pipeline has loaded, the call completes at once, the style is
  /// applied later, and a refusal only reaches the log. That can still be so
  /// right after `initialize()` completes, and again during every reload.
  ///
  /// Throws a [RangeError] if a level is outside LG's documented range.
  static Future<void> setSubtitleStyle(
    VideoPlayerController controller,
    WebosSubtitleStyle style,
  ) => _act(controller, (p, id) => p.setSubtitleStyle(id, style));

  /// Loads subtitles from the file at [url] (a sidecar file, such as SMI).
  ///
  /// Then show them with [setSubtitleEnabled]. LG does not say whether the file
  /// must also be selected: if no text appears, call [selectExternalSubtitle]
  /// too.
  ///
  /// [preferredEncodings] goes to the platform as it is: one or more encoding
  /// names separated by commas, such as `EUC-KR,WINDOWS-1252` or `UTF-8`. LG
  /// documents no list of accepted names for this call. Always pass it: null
  /// sends an empty string, whose meaning LG does not document.
  ///
  /// The file belongs to the player and is loaded again after every reload. A
  /// refusal, and a call made before the pipeline has loaded, behave as in
  /// [setSubtitleStyle]. A platform that accepts the call may still fail to
  /// fetch or read the file; that is not reported.
  ///
  /// Throws an [ArgumentError] if [url] has no scheme.
  static Future<void> setSubtitleSource(
    VideoPlayerController controller,
    Uri url, {
    String? preferredEncodings,
  }) => _act(
    controller,
    (p, id) =>
        p.setSubtitleSource(id, url, preferredEncodings: preferredEncodings),
  );

  /// What `controller.value.duration` is for a live stream: 100 years.
  ///
  /// It stands for "no duration". The stock controller limits the position to
  /// the duration and counts a video as completed when the two are equal, so
  /// zero or a negative value would show every live stream as completed. When a
  /// live stream ends, the controller sets its position to this value too.
  ///
  /// Do not show it or compute with it. [isLive] is the way to tell a live
  /// stream. The duration keeps this value when [isLive] turns false later;
  /// [duration] then has the real one.
  static const Duration liveDuration = kLiveDuration;

  /// Whether the player plays a live stream: one for which the platform had
  /// told no duration when it finished loading.
  ///
  /// LG does not document how a live stream shows itself. So a live stream for
  /// which the TV reports a duration counts as a normal video here, and a
  /// video without one as live.
  ///
  /// A live stream has no seeking: `controller.seekTo` does nothing. It is not
  /// looped, and loading it again (for example after Home) starts where the TV
  /// starts a live stream. This also hits a video or audio file for which the
  /// TV tells no duration.
  ///
  /// It can change when the stream is loaded again, for example because a live
  /// stream has ended.
  static bool isLive(VideoPlayerController controller) =>
      _read(controller, false, (p, id) => p.isLive(id));

  /// How long the video is; null while it is live or not known.
  ///
  /// Use this instead of `controller.value.duration` when that equals
  /// [liveDuration]: the controller takes a duration only once, so it keeps that
  /// value after a live stream has ended and has a duration.
  static Duration? duration(VideoPlayerController controller) =>
      _read(controller, null, (p, id) => p.duration(id));

  /// Whether the platform says that the stream can seek (`seekable` in LG's
  /// `sourceInfo`); null if the platform did not say.
  static bool? isSeekable(VideoPlayerController controller) =>
      _read(controller, null, (p, id) => p.isSeekable(id));

  /// Takes a live stream back to where the TV starts one, by loading it again.
  ///
  /// LG documents no event that tells the live edge, so there is no target to
  /// seek to. The controller buffers briefly. The playing or paused state and
  /// everything the app chose are kept. How far behind the live edge the TV
  /// starts is not documented.
  ///
  /// While the stream is loading or the app is hidden this does nothing more:
  /// that load starts there anyway. Fails with a [StateError] if the stream is
  /// not live or the player has failed, and with a [PlatformException] if the
  /// stream cannot be loaded again.
  static Future<void> seekToLiveEdge(VideoPlayerController controller) =>
      _act(controller, (p, id) => p.seekToLiveEdge(id));

  /// The rendition the platform last reported as playing; null until it
  /// reports one. This can be stale: LG promises the report (`videoInfo`) only
  /// before playback starts, not on every adaptive switch.
  static WebosVideoRendition? currentRendition(
    VideoPlayerController controller,
  ) => _read(controller, null, (p, id) => p.currentRendition(id));
}
