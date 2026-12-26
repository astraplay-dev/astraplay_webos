import 'package:flutter/services.dart';

import 'log.dart';
import 'messages.g.dart';
import 'subtitle_style.dart';

/// What the native player needs to create a pipeline.
class CreateRequest {
  /// Creates a request.
  const CreateRequest({
    required this.windowId,
    this.asset,
    this.packageName,
    this.uri,
    this.formatHint,
    this.httpHeaders = const <String, String>{},
    this.drm,
    this.maxVideoSize,
    this.startPosition,
    this.retryNetworkErrors = false,
    this.lowDelayMode = false,
  });

  /// Exported window the video plane renders to.
  final String windowId;

  /// Asset key, for asset sources.
  final String? asset;

  /// Package of [asset], if any.
  final String? packageName;

  /// URL or file URI.
  final String? uri;

  /// `hls`, `dash`, `ss`, `other`, or null.
  final String? formatHint;

  /// Request headers. The platform ignores them today.
  final Map<String, String> httpHeaders;

  /// DRM map from `WebosDrmConfig.toNativeMap`.
  final Map<String, Object?>? drm;

  /// The largest video size adaptive streaming may pick.
  final Size? maxVideoSize;

  /// Where the first load starts.
  final Duration? startPosition;

  /// Whether a network error keeps the player and sends a `networkError`
  /// event instead of failing it.
  final bool retryNetworkErrors;

  /// Whether to set `lowDelayMode` in the load option.
  final bool lowDelayMode;
}

/// The native player, behind a seam so the Dart layer is testable off-device.
abstract class NativeApi {
  /// Starts the native plugin.
  Future<void> initialize();

  /// Whether the platform's events are logged at info level instead of debug,
  /// and the native log lines from that level on are printed in Dart too.
  /// Works before any player exists.
  Future<void> setVerboseLogging(bool enabled);

  /// Creates a player and returns its id.
  Future<int> create(CreateRequest request);

  /// Disposes a player. Native unloads the pipeline first and replies like
  /// [unload].
  Future<void> dispose(int id);

  /// Sets looping.
  Future<void> setLooping(int id, bool looping);

  /// Plays.
  Future<void> play(int id);

  /// Pauses.
  Future<void> pause(int id);

  /// Seeks. While the pipeline is loading, native seeks once it has loaded.
  Future<void> seekTo(int id, Duration position);

  /// Current position.
  Future<Duration> position(int id);

  /// Sets playback speed. Fails with `speed_failed` when the platform refuses
  /// it. It can also refuse later, with a `speedRefused` event.
  Future<void> setPlaybackSpeed(int id, double speed);

  /// Selects a track; [type] is `audio`, `text`, `externalText` or `video`.
  /// Fails with `select_failed` when the platform refuses it, or when the
  /// pipeline is not loaded.
  Future<void> selectTrack(int id, String type, int index);

  /// Shows or hides subtitles. Fails like [setSubtitleStyle].
  Future<void> setSubtitleEnabled(int id, bool enabled);

  /// Shifts subtitles by [offsetMs]. Fails like [setSubtitleStyle].
  Future<void> setSubtitleSync(int id, int offsetMs);

  /// Sets the non-null fields of [style]. Fails with `subtitle_failed` when the
  /// platform refuses one, or when the pipeline is not loaded.
  Future<void> setSubtitleStyle(int id, WebosSubtitleStyle style);

  /// Loads the subtitle file at [url]. Fails like [setSubtitleStyle].
  Future<void> setSubtitleSource(
    int id,
    String url,
    String? preferredEncodings,
  );

  /// Unloads the pipeline but keeps the player (app hidden, or a reload).
  ///
  /// Completes when the window may be destroyed: the platform has confirmed
  /// the unload (`unloadCompleted`), or has not for 3 s after
  /// `NDL_MediaUnload()` returned. At once if nothing is loaded or the player
  /// is gone. Works for a player that native disposed after an error too.
  Future<void> unload(int id);

  /// Loads the pipeline again into [windowId], at the position and in the
  /// playing state it had when it was unloaded. Fails when native no longer
  /// has the player or the platform refuses the load; in the second case the
  /// player also gets an error event and native disposes it.
  Future<void> reload(int id, String windowId);

  /// Reports the network error that the last `networkError` event was about,
  /// like any other player error. Native then disposes the player. Does
  /// nothing if the player is gone.
  Future<void> giveUp(int id);

  /// Raw events for player [id].
  Stream<Object?> events(int id);

  /// App lifecycle as the native side sees it: `resumed`, `hidden` or `other`.
  Stream<String> appLifecycle();
}

/// [NativeApi] over the pigeon and method channels of the native plugin.
class PigeonNativeApi implements NativeApi {
  final WebOsVideoPlayerApi _api = WebOsVideoPlayerApi();
  static const MethodChannel _aux = MethodChannel('videoplayer_webos');
  static const EventChannel _lifecycle = EventChannel(
    'webos/video_player/events',
  );

  @override
  Future<void> initialize() => _api.initialize();

  @override
  Future<void> setVerboseLogging(bool enabled) {
    _aux.setMethodCallHandler(_onNativeCall);
    return _aux.invokeMethod<void>('verboseLogging', <String, Object?>{
      'enabled': enabled,
    });
  }

  static Future<void> _onNativeCall(MethodCall call) {
    if (call.method != 'log') throw MissingPluginException();
    return printNativeLines(call.arguments as List<Object?>);
  }

  @override
  Future<int> create(CreateRequest request) async => (await _api.create(
    CreateMessage(
      windowId: request.windowId,
      asset: request.asset,
      packageName: request.packageName,
      uri: request.uri,
      formatHint: request.formatHint,
      httpHeaders: request.httpHeaders,
      drmConfigs: request.drm,
      maxVideoWidth: request.maxVideoSize?.width.round(),
      maxVideoHeight: request.maxVideoSize?.height.round(),
      startPosition: request.startPosition?.inMilliseconds,
      retryNetworkErrors: request.retryNetworkErrors,
      lowDelayMode: request.lowDelayMode,
    ),
  )).textureId;

  @override
  Future<void> dispose(int id) => _api.dispose(TextureMessage(textureId: id));

  @override
  Future<void> setLooping(int id, bool looping) =>
      _api.setLooping(LoopingMessage(textureId: id, isLooping: looping));

  @override
  Future<void> play(int id) => _api.play(TextureMessage(textureId: id));

  @override
  Future<void> pause(int id) => _api.pause(TextureMessage(textureId: id));

  @override
  Future<void> seekTo(int id, Duration position) => _api.seekTo(
    PositionMessage(textureId: id, position: position.inMilliseconds),
  );

  @override
  Future<Duration> position(int id) async => Duration(
    milliseconds: (await _api.position(TextureMessage(textureId: id))).position,
  );

  @override
  Future<void> setPlaybackSpeed(int id, double speed) =>
      _api.setPlaybackSpeed(PlaybackSpeedMessage(textureId: id, speed: speed));

  @override
  Future<void> selectTrack(int id, String type, int index) => _api.selectTrack(
    TrackMessage(textureId: id, trackType: type, trackIndex: index),
  );

  @override
  Future<void> setSubtitleEnabled(int id, bool enabled) => _api
      .setSubtitleEnable(SubtitleEnableMessage(textureId: id, enable: enabled));

  @override
  Future<void> setSubtitleSync(int id, int offsetMs) => _api.setSubtitleSync(
    SubtitleSyncMessage(textureId: id, offset: offsetMs),
  );

  @override
  Future<void> setSubtitleStyle(int id, WebosSubtitleStyle style) =>
      _api.setSubtitleStyle(
        SubtitleStyleMessage(
          textureId: id,
          color: style.color?.name,
          fontSize: style.fontSize,
          position: style.position,
          encoding: style.encoding?.value,
        ),
      );

  @override
  Future<void> setSubtitleSource(
    int id,
    String url,
    String? preferredEncodings,
  ) => _api.setSubtitleSource(
    SubtitleSourceMessage(
      textureId: id,
      url: url,
      preferredEncodings: preferredEncodings,
    ),
  );

  @override
  Future<void> unload(int id) =>
      _aux.invokeMethod<void>('unload', <String, Object?>{'textureId': id});

  @override
  Future<void> reload(int id, String windowId) => _aux.invokeMethod<void>(
    'reload',
    <String, Object?>{'textureId': id, 'windowId': windowId},
  );

  @override
  Future<void> giveUp(int id) =>
      _aux.invokeMethod<void>('giveUp', <String, Object?>{'textureId': id});

  @override
  Stream<Object?> events(int id) => EventChannel(
    'flutter.io/videoPlayer/videoEvents$id',
  ).receiveBroadcastStream();

  @override
  Stream<String> appLifecycle() => _lifecycle
      .receiveBroadcastStream()
      .where((dynamic e) => e is Map && e['event'] == 'appLifecycleState')
      .map((dynamic e) {
        final state = (e as Map)['state'] as String;
        if (state == 'AppLifecycleState.resumed' ||
            state == 'AppLifecycleState.inactive') {
          return 'resumed';
        }
        if (state == 'AppLifecycleState.hidden') return 'hidden';
        return 'other';
      });
}
