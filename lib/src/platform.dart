import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'drm.dart';
import 'events.dart';
import 'log.dart';
import 'native_api.dart';
import 'source_options.dart';
import 'stream_audio.dart';
import 'subtitle_style.dart';
import 'tracks.dart';
import 'video_surface.dart';
import 'window_host.dart';

/// One call of `selectVideoTrack` that has not finished.
class _VideoRequest {
  _VideoRequest(this.index);

  final int? index;
  late final Future<void> done;
}

class _Player {
  _Player(this.windowId, {this.uri});

  String? windowId;

  final String? uri;

  /// The file set with `setSubtitleSource`.
  String? subtitleUrl;

  /// What [logMessage] must cut in messages about this player.
  Iterable<String> get urls => <String>[?uri, ?subtitleUrl];
  bool initialized = false;
  Size size = Size.zero;
  List<WebosMediaTrack> audio = const <WebosMediaTrack>[];
  List<WebosMediaTrack> subtitles = const <WebosMediaTrack>[];
  int selectedAudio = -1;
  List<WebosVideoRendition> video = const <WebosVideoRendition>[];
  WebosVideoRendition? rendition;

  /// The rendition the app asked for; null is adaptive streaming.
  int? wantedVideo;

  /// The rendition the current pipeline was switched to; null while it is
  /// adaptive. A new pipeline always starts adaptive.
  int? appliedVideo;

  /// The last rendition the platform accepted; what a refused one falls back
  /// to. Unlike [appliedVideo] it outlives the pipeline.
  int? acceptedVideo;

  /// The newest unfinished selection.
  _VideoRequest? videoRequest;

  /// Whether the pipeline has loaded; native refuses settings before that.
  bool loaded = false;

  bool live = false;

  /// Null if the platform did not say.
  bool? seekable;

  /// Null while live or not known.
  Duration? duration;

  /// Whether native disposed the player after an error.
  bool failed = false;

  /// What the app set and a new pipeline does not know, by kind. See [WebosVideoPlayerPlatform._setAndKeep].
  final Map<String, Future<void> Function()> kept =
      <String, Future<void> Function()>{};

  /// The last of each kind that native accepted; what a refused one falls back
  /// to.
  final Map<String, Future<void> Function()> accepted =
      <String, Future<void> Function()>{};

  /// The last of each kind sent to the current pipeline, and whether native
  /// accepted it.
  final Map<String, ({Future<void> Function() apply, Future<bool> accepted})>
  sent = <String, ({Future<void> Function() apply, Future<bool> accepted})>{};
  WebosLicenseCallback? license;

  /// The app's policy; null reports every error at once.
  WebosRetryPolicy? retry;

  /// Attempts since a load last played for a while, see [retry].
  int retries = 0;

  /// Runs while an attempt waits for its time.
  Timer? retryTimer;

  void cancelRetry() {
    retryTimer?.cancel();
    retryTimer = null;
  }

  final ValueNotifier<int> revision = ValueNotifier<int>(0);

  void pipelineGone() {
    loaded = false;
    appliedVideo = null;
    sent.clear();
  }
}

/// `video_player` backend for LG webOS TV.
class WebosVideoPlayerPlatform extends VideoPlayerPlatform {
  /// Creates the backend.
  WebosVideoPlayerPlatform()
    : this.withHost(PigeonNativeApi(), MethodChannelWindowHost());

  /// Creates the backend on other hosts than the TV's, for tests.
  @internal
  WebosVideoPlayerPlatform.withHost(this._api, this._windows) {
    _audio = StreamAudio(() => lunaCall);
    current = this;
  }

  /// The most recently created backend; used by `WebosVideoPlayer`.
  @internal
  static WebosVideoPlayerPlatform? current;

  /// Registers this class as the `video_player` backend.
  static void registerWith() {
    VideoPlayerPlatform.instance = WebosVideoPlayerPlatform();
  }

  /// How long to wait for native's reply to an unload before destroying the
  /// window anyway, so that a lost reply cannot stop all lifecycle work.
  ///
  /// Native always replies: when the platform has confirmed the unload, or 3 s
  /// after `NDL_MediaUnload()` returned. When the app is hidden, all players
  /// are asked at once but native makes these calls one after another, and LG
  /// does not say how long one takes. So this is far longer than 3 s.
  @internal
  static const Duration unloadTimeout = Duration(seconds: 30);

  /// How long a load must have played, since its last seek, before the attempts
  /// of [WebosRetryPolicy] are counted anew. A stream that fails at the same
  /// place every time must run out of them.
  static const Duration _retryProgress = Duration(seconds: 10);

  static const MethodChannel _drmChannel = MethodChannel(
    'dev.flutter.video_player_drm.drm',
  );

  final NativeApi _api;
  final WindowHost _windows;
  late final StreamAudio _audio;

  /// Options attached to URLs before their players are created.
  @internal
  final SourceRegistry sources = SourceRegistry();

  final Map<int, _Player> _players = <int, _Player>{};
  StreamSubscription<String>? _lifecycle;
  // Lifecycle transitions run one after another, never interleaved.
  Future<void> _lifecycleWork = Future<void>.value();
  bool _hidden = false;

  /// See `WebosVideoPlayer.lunaCall`.
  @internal
  LunaCall? lunaCall;

  /// See `WebosVideoPlayer.verboseLogging`.
  @internal
  bool get verboseLogging => _verboseLogging;
  bool _verboseLogging = false;
  set verboseLogging(bool enabled) {
    _verboseLogging = enabled;
    // Fails before there is a binding. [init] sends it again.
    unawaited(_sendVerboseLogging().catchError((Object _) {}));
  }

  Future<void> _sendVerboseLogging() async =>
      _api.setVerboseLogging(_verboseLogging);

  @override
  Future<void> init() async {
    for (final _Player player in _players.values) {
      player.cancelRetry();
    }
    _players.clear();
    _lifecycle ??= _api.appLifecycle().listen(_onLifecycle);
    _drmChannel.setMethodCallHandler(_onDrmCall);
    // Also when it is off: native keeps it over a hot restart. Nothing is awaited
    // before initialize(), which disposes all players: video_player does not wait
    // for this method, so a player could be created first.
    unawaited(
      _sendVerboseLogging().catchError(
        (Object e) =>
            logMessage('astraplay_webos: verbose logging not sent: $e'),
      ),
    );
    await _api.initialize();
  }

  @override
  Future<int?> createWithOptions(VideoCreationOptions options) async {
    final DataSource source = options.dataSource;
    final bool isAsset = source.sourceType == DataSourceType.asset;
    final String? uri = isAsset ? null : source.uri;
    final WebosSourceOptions? extra = uri == null ? null : sources.take(uri);
    final String? windowId = await _windows.create();
    final CreateRequest request = CreateRequest(
      windowId: windowId ?? 'invalid',
      asset: source.asset,
      packageName: source.package,
      uri: uri,
      formatHint: source.sourceType == DataSourceType.network
          ? _formats[source.formatHint]
          : null,
      httpHeaders: source.httpHeaders,
      drm: extra?.drm?.toNativeMap(),
      maxVideoSize: extra?.maxVideoSize,
      startPosition: extra?.startPosition,
      retryNetworkErrors: extra?.retry != null,
      lowDelayMode: extra?.lowDelayMode ?? false,
    );
    final int id;
    try {
      id = await _api.create(request);
    } catch (_) {
      // No player, so nothing renders to the window.
      if (windowId != null) {
        try {
          await _windows.dispose(windowId);
        } catch (e) {
          logMessage('astraplay_webos: destroying window failed: $e');
        }
      }
      rethrow;
    }
    final _Player player = _Player(windowId, uri: uri)
      ..license = extra?.drm?.licenseCallback
      ..retry = extra?.retry;
    _players[id] = player;
    if (_hidden) {
      await _serial(() async {
        // Re-checked when it runs: a resume may have been queued first.
        if (_hidden && identical(_players[id], player)) {
          await _releaseWindow(id);
        }
      });
    }
    return id;
  }

  /// Unloads the pipeline first, then destroys the window it renders to.
  /// Destroying the window under a live decoder can hang the compositor
  /// (lg-flutter-webos/plugins issue #4). Native replies once the platform has
  /// confirmed the unload, at most 3 s after `NDL_MediaUnload()` returned.
  @override
  Future<void> dispose(int playerId) async {
    final _Player? player = _players.remove(playerId);
    player?.cancelRetry();
    _audio.forget(playerId);
    try {
      await _api.dispose(playerId);
    } finally {
      // Null if a running _releaseWindow has it; that one waits for the same
      // unload.
      final String? windowId = player?.windowId;
      player?.windowId = null;
      if (windowId != null) await _windows.dispose(windowId);
    }
  }

  @override
  Future<void> setLooping(int playerId, bool looping) =>
      _api.setLooping(playerId, looping);

  @override
  Future<void> play(int playerId) => _api.play(playerId);

  @override
  Future<void> pause(int playerId) => _api.pause(playerId);

  /// Only 0.0 (mute, needs [lunaCall]) and 1.0 are supported.
  @override
  Future<void> setVolume(int playerId, double volume) =>
      _audio.setVolume(playerId, volume);

  /// Does nothing on a live stream: no target is known to be in its window.
  ///
  /// `VideoPlayerController` seeks to the duration when a video ends. For a
  /// stream that was live when it was initialized that is [kLiveDuration],
  /// which is no position, so it is never sent. A rewind from there is limited
  /// to the real duration.
  @override
  Future<void> seekTo(int playerId, Duration position) async {
    if (isLive(playerId) || position >= kLiveDuration) return;
    final Duration? end = duration(playerId);
    await _api.seekTo(playerId, end != null && position > end ? end : position);
  }

  @override
  Future<Duration> getPosition(int playerId) => _api.position(playerId);

  /// Fails if the platform refuses [speed]; the one it accepted before then
  /// stays. Until the pipeline has loaded, and when the platform refuses it
  /// only afterwards, that only reaches the log.
  @override
  Future<void> setPlaybackSpeed(int playerId, double speed) => _setAndKeep(
    playerId,
    'speed',
    () => _api.setPlaybackSpeed(playerId, speed),
  );

  /// Not supported by the platform; ignored.
  @override
  Future<void> setMixWithOthers(bool mixWithOthers) async {}

  @override
  Stream<VideoEvent> videoEventsFor(int playerId) =>
      _api.events(playerId).map((Object? raw) {
        final ParsedEvent e = parseNativeEvent(raw);
        final _Player? player = _players[playerId];
        if (player != null) {
          if (e.video.eventType == VideoEventType.initialized) {
            player.initialized = true;
          }
          if (e.size != null) {
            player.size = e.size!;
            player.audio = e.audioTracks ?? player.audio;
            player.subtitles = e.subtitleTracks ?? player.subtitles;
            player.video = e.videoTracks ?? player.video;
            player.revision.value++;
          }
          player.rendition = e.rendition ?? player.rendition;
          if (e.stream case final stream?) {
            player.live = stream.live;
            player.seekable = stream.seekable;
            player.duration = stream.duration;
          }
          if (e.pipelineLoaded != null) {
            if (e.pipelineLoaded == false) {
              player.pipelineGone();
            } else if (!player.loaded) {
              player.loaded = true;
              unawaited(_serial(() => _applyKept(playerId, player)));
            }
            player.revision.value++;
          }
          if (e.mediaId != null) _audio.onMediaId(playerId, e.mediaId!);
          if (e.speedRefused case final refusal?) {
            _onSpeedRefused(playerId, player, refusal.refused, refusal.speed);
          }
          final Duration? played = e.playedUntilNetworkError;
          if (played != null) {
            _onNetworkError(playerId, player, played);
          }
          if (e.failed) {
            player.failed = true;
            player.cancelRetry();
            unawaited(_releaseWindow(playerId));
          }
        }
        return e.video;
      });

  @override
  Widget buildViewWithOptions(VideoViewOptions options) =>
      WebosVideoSurface(platform: this, playerId: options.playerId);

  @override
  bool isAudioTrackSupportAvailable() => true;

  /// Track ids are the platform's indexes as strings. The selected track is
  /// the last one the app chose and the platform accepted. Before that none is:
  /// the platform does not say which one plays.
  @override
  Future<List<VideoAudioTrack>> getAudioTracks(int playerId) async {
    final _Player? player = _players[playerId];
    if (player == null) return const <VideoAudioTrack>[];
    return <VideoAudioTrack>[
      for (final WebosMediaTrack t in player.audio)
        VideoAudioTrack(
          id: '${t.index}',
          label: t.language.isEmpty ? null : t.language,
          language: t.language.isEmpty ? null : t.language,
          isSelected: t.index == player.selectedAudio,
        ),
    ];
  }

  /// Fails if the platform refuses the track; the one it accepted before is
  /// then the one a reload gets. Until the pipeline has loaded, a refusal only
  /// reaches the log.
  @override
  Future<void> selectAudioTrack(int playerId, String trackId) async {
    final int? index = int.tryParse(trackId);
    final _Player? player = _players[playerId];
    final int count = player?.audio.length ?? 0;
    if (index == null || index < 0 || index >= count) {
      throw ArgumentError.value(trackId, 'trackId', 'no such audio track');
    }
    return _setAndKeep(playerId, 'audio', () async {
      try {
        await _api.selectTrack(playerId, 'audio', index);
      } catch (_) {
        // A new pipeline refused what the one before it took.
        if (player!.loaded && player.selectedAudio == index) {
          player.selectedAudio = -1;
        }
        rethrow;
      }
      player!.selectedAudio = index;
    });
  }

  @override
  bool isVideoTrackSupportAvailable() => true;

  /// Track ids are the platform's indexes as strings. The selected track is
  /// the one the app chose: the platform does not confirm a switch. None is
  /// selected while streaming is adaptive.
  @override
  Future<List<VideoTrack>> getVideoTracks(int playerId) async {
    final _Player? player = _players[playerId];
    if (player == null) return const <VideoTrack>[];
    return <VideoTrack>[
      for (final (int i, WebosVideoRendition r) in player.video.indexed)
        VideoTrack(
          id: '$i',
          isSelected: i == player.wantedVideo,
          width: r.width,
          height: r.height,
          bitrate: r.bitrate,
          frameRate: r.frameRate,
          codec: r.codec,
        ),
    ];
  }

  /// Plays only [track]; null returns to adaptive streaming.
  ///
  /// A selection made while the pipeline is loading, or while the app is
  /// hidden, is applied when it has loaded, after this future completes. It
  /// is applied again after every reload.
  ///
  /// The platform has no "adaptive" track index, so null loads the pipeline
  /// again, which starts adaptive. Playback is interrupted, but the position,
  /// the playing or paused state and everything the app set are kept. Null does
  /// nothing if no track was selected. If the video cannot be loaded again the
  /// future fails with code `reload_failed`.
  ///
  /// If the platform refuses [track] the future fails and the track that was
  /// selected before stays selected. A call overtaken by a newer one completes
  /// without being sent.
  @override
  Future<void> selectVideoTrack(int playerId, VideoTrack? track) async {
    final _Player? player = _players[playerId];
    int? index;
    if (track != null) {
      index = int.tryParse(track.id);
      final int count = player?.video.length ?? 0;
      if (index == null || index < 0 || index >= count) {
        throw ArgumentError.value(track.id, 'track.id', 'no such video track');
      }
    }
    if (player == null) return;
    final _VideoRequest? last = player.videoRequest;
    if (last != null && last.index == index) return last.done;
    final _VideoRequest request = player.videoRequest = _VideoRequest(index);
    player.wantedVideo = index;
    request.done = _serial(() async {
      if (!identical(player.videoRequest, request)) return;
      try {
        await _syncVideo(playerId, player);
      } finally {
        if (identical(player.videoRequest, request)) {
          player.videoRequest = null;
        }
      }
    });
    return request.done;
  }

  // ---- webOS extras, reached through WebosVideoPlayer --------------------

  /// Throws a [StateError] if the player is not there yet or any more, so that
  /// nothing the app asks for is lost without a word. With [working] also if it
  /// has failed.
  @internal
  void checkReady(int playerId, {bool working = false}) {
    final _Player? player = _players[playerId];
    if (player == null || !player.initialized) {
      throw StateError(
        'The controller is not initialized, or already disposed. Wait for '
        'initialize() first.',
      );
    }
    if (working && player.failed) throw StateError('The player has failed.');
  }

  /// The rendition the platform last reported as playing.
  @internal
  WebosVideoRendition? currentRendition(int playerId) =>
      _players[playerId]?.rendition;

  /// Whether the stream is live; see `WebosVideoPlayer.isLive`.
  @internal
  bool isLive(int playerId) => _players[playerId]?.live ?? false;

  /// How long the video is; see `WebosVideoPlayer.duration`.
  @internal
  Duration? duration(int playerId) => _players[playerId]?.duration;

  /// What the platform said; see `WebosVideoPlayer.isSeekable`.
  @internal
  bool? isSeekable(int playerId) => _players[playerId]?.seekable;

  /// See `WebosVideoPlayer.seekToLiveEdge`. Native starts every load of a live
  /// stream without a position.
  @internal
  Future<void> seekToLiveEdge(int playerId) async {
    final _Player? player = _players[playerId];
    if (player == null || !player.live) {
      throw StateError('The stream is not live.');
    }
    if (player.failed) throw StateError('The player has failed.');
    await _serial(() async {
      if (!identical(_players[playerId], player) || !player.live) return;
      if (player.loaded) {
        await _releaseWindow(playerId);
        if (!identical(_players[playerId], player)) return;
      } else if (player.windowId != null || _hidden || player.failed) {
        return; // Loading, or the return to the app loads it.
      }
      await _reloadInto(playerId, player);
    });
  }

  /// Subtitle tracks reported at initialization.
  @internal
  List<WebosMediaTrack> subtitleTracks(int playerId) =>
      _players[playerId]?.subtitles ?? const <WebosMediaTrack>[];

  /// Selects embedded subtitle track [index].
  @internal
  Future<void> selectSubtitleTrack(int playerId, int index) =>
      _selectSubtitle(playerId, 'text', index);

  /// Selects the subtitle file set with [setSubtitleSource]; see
  /// `WebosVideoPlayer.selectExternalSubtitle`.
  @internal
  Future<void> selectExternalSubtitle(int playerId, {int index = 0}) async {
    RangeError.checkNotNegative(index, 'index');
    return _selectSubtitle(playerId, 'externalText', index);
  }

  /// The track types are from "webOS NDK API Reference Guide" p. 36: `text`
  /// selects an internal, `externalText` an external subtitle track. They
  /// share one kind, so the newest selection is the one a reload gets.
  Future<void> _selectSubtitle(int playerId, String type, int index) =>
      _setAndKeep(
        playerId,
        'subtitleTrack',
        () => _api.selectTrack(playerId, type, index),
      );

  /// Shows or hides subtitles.
  @internal
  Future<void> setSubtitleEnabled(int playerId, bool enabled) => _setAndKeep(
    playerId,
    'subtitleEnabled',
    () => _api.setSubtitleEnabled(playerId, enabled),
  );

  /// Shifts subtitles by [offset].
  @internal
  Future<void> setSubtitleSync(int playerId, Duration offset) => _setAndKeep(
    playerId,
    'subtitleSync',
    () => _api.setSubtitleSync(playerId, offset.inMilliseconds),
  );

  /// Changes the non-null fields of [style]; see
  /// `WebosVideoPlayer.setSubtitleStyle`.
  @internal
  Future<void> setSubtitleStyle(int playerId, WebosSubtitleStyle style) async {
    style.checkRanges();
    // One kind and one call per field: a later style keeps the fields it does
    // not set, and a refused field does not undo the others.
    final List<(String, WebosSubtitleStyle)> fields =
        <(String, WebosSubtitleStyle)>[
          if (style.color != null)
            ('subtitleColor', WebosSubtitleStyle(color: style.color)),
          if (style.fontSize != null)
            ('subtitleFontSize', WebosSubtitleStyle(fontSize: style.fontSize)),
          if (style.position != null)
            ('subtitlePosition', WebosSubtitleStyle(position: style.position)),
          if (style.encoding != null)
            ('subtitleEncoding', WebosSubtitleStyle(encoding: style.encoding)),
        ];
    (Object, StackTrace)? refused;
    await Future.wait(<Future<void>>[
      for (final (String kind, WebosSubtitleStyle field) in fields)
        _setAndKeep(
          playerId,
          kind,
          () => _api.setSubtitleStyle(playerId, field),
        ).catchError((Object e, StackTrace stack) {
          if (refused == null) {
            refused = (e, stack);
          } else {
            logMessage(
              'astraplay_webos($playerId): $kind refused: $e',
              urls: _players[playerId]?.urls ?? const <String>[],
            );
          }
        }),
    ]);
    if (refused case (final Object e, final StackTrace stack)) {
      Error.throwWithStackTrace(e, stack);
    }
  }

  /// Loads subtitles from the file at [url]; see
  /// `WebosVideoPlayer.setSubtitleSource`.
  @internal
  Future<void> setSubtitleSource(
    int playerId,
    Uri url, {
    String? preferredEncodings,
  }) async {
    // NDL_media.h: "fully qualified url to the media subtitle".
    if (!url.hasScheme) {
      throw ArgumentError.value(url, 'url', 'must be a complete URL');
    }
    _players[playerId]?.subtitleUrl = '$url';
    return _setAndKeep(
      playerId,
      'subtitleSource',
      () => _api.setSubtitleSource(playerId, '$url', preferredEncodings),
    );
  }

  // ---- surface support, used by WebosVideoSurface -------------------------

  /// Bumps whenever the surface must be placed again.
  @internal
  ValueListenable<int> surfaceRevision(int playerId) =>
      _players[playerId]?.revision ?? _never;
  static final ValueNotifier<int> _never = ValueNotifier<int>(0);

  /// Source video size; zero before initialization, and possibly after it
  /// until the platform reports the size (a `videoSize` event).
  @internal
  Size sourceSize(int playerId) => _players[playerId]?.size ?? Size.zero;

  /// Whether the player has sent its `initialized` event.
  @internal
  bool isInitialized(int playerId) => _players[playerId]?.initialized ?? false;

  /// Moves the video plane to [destination] (global logical pixels). While
  /// the source size is unknown this sends LG's srcRect-only resize; it is
  /// sent again with the size once a `videoSize` event arrives.
  @internal
  Future<void> placeSurface(int playerId, Rect destination) async {
    final _Player? player = _players[playerId];
    final String? windowId = player?.windowId;
    if (player == null || windowId == null || !player.initialized) return;
    await _windows.resize(windowId, player.size, destination);
  }

  /// Whether the player currently has a window to show video in.
  @internal
  bool hasWindow(int playerId) => _players[playerId]?.windowId != null;

  // ---- internals ----------------------------------------------------------

  /// Remembers a setting of [kind] and applies it: now, or once the pipeline
  /// has loaded. A new pipeline knows none of them, so [_applyKept] sends them
  /// again after every load. Every setting that must survive a reload goes
  /// through here; [apply] must be safe to call again. Fails if native refuses
  /// it; the last accepted one of that kind is then remembered instead.
  Future<void> _setAndKeep(
    int id,
    String kind,
    Future<void> Function() apply,
  ) async {
    final _Player? player = _players[id];
    if (player == null) return;
    player.kept
      ..remove(kind) // Move it to the end.
      ..[kind] = apply;
    if (player.loaded) await _sendKept(id, player, kind, apply);
  }

  Future<void> _sendKept(
    int id,
    _Player player,
    String kind,
    Future<void> Function() apply,
  ) async {
    final Completer<bool> accepted = Completer<bool>();
    player.sent[kind] = (apply: apply, accepted: accepted.future);
    try {
      await apply();
      player.accepted[kind] = apply;
      accepted.complete(true);
    } catch (_) {
      // Listeners run after the fallback below is in place.
      accepted.complete(false);
      // No pipeline any more, so not a refusal: the next one gets it.
      if (!identical(_players[id], player) || !player.loaded) return;
      if (identical(player.kept[kind], apply)) {
        final Future<void> Function()? earlier = player.accepted[kind];
        if (earlier == null) {
          player.kept.remove(kind);
        } else {
          player.kept[kind] = earlier;
        }
      }
      rethrow;
    }
  }

  /// The kinds a new pipeline gets first, in this order: the subtitle file
  /// must be known before a track of it is selected, and is shown last. The
  /// order in which the app set them does not matter.
  static const List<String> _firstKinds = <String>[
    'speed',
    'audio',
    'subtitleSource',
    'subtitleTrack',
    'subtitleEnabled',
  ];

  /// Sends a freshly loaded pipeline what the app set. Runs in [_serial];
  /// never throws.
  Future<void> _applyKept(int id, _Player player) async {
    for (final String kind in <String>{
      ..._firstKinds,
      ...player.kept.keys, // The rest, in the order it was set.
    }) {
      Future<void> Function()? tried;
      while (true) {
        if (!identical(_players[id], player) || !player.loaded) return;
        // Looked up now: the app may have changed it meanwhile, and a refused
        // one was replaced by the one accepted before it.
        final Future<void> Function()? apply = player.kept[kind];
        if (apply == null || identical(apply, tried)) break;
        tried = apply;
        // The app set it while this ran, and it is already on its way.
        final sent = player.sent[kind];
        if (sent != null && identical(sent.apply, apply)) {
          if (await sent.accepted) break;
          continue;
        }
        try {
          await _sendKept(id, player, kind, apply);
          break;
        } catch (e) {
          logMessage(
            'astraplay_webos($id): $kind lost in reload: $e',
            urls: player.urls,
          );
        }
      }
    }
    // An unfinished selection applies itself, and gets its own error.
    if (player.videoRequest != null || player.wantedVideo == null) return;
    try {
      await _syncVideo(id, player);
    } catch (e) {
      logMessage(
        'astraplay_webos($id): video track lost in reload: $e',
        urls: player.urls,
      );
    }
  }

  /// Brings the pipeline to the wanted rendition. Runs in [_serial], and
  /// reads the wanted state when it runs, not when it was queued.
  Future<void> _syncVideo(int id, _Player player) async {
    if (!identical(_players[id], player)) return;
    // Only now: an overtaken null never gets here, and the pipeline then still
    // plays the accepted rendition.
    if (player.wantedVideo == null) player.acceptedVideo = null;
    if (!player.loaded) {
      // Loading or hidden: [_applyKept] comes back here. But after a reload
      // that got no window nothing is loading, so try that again.
      if (player.windowId == null && !_hidden && !player.failed) {
        await _reloadInto(id, player);
      }
      return;
    }
    final int? want = player.wantedVideo;
    if (want == player.appliedVideo) return;
    if (want != null) {
      try {
        await _api.selectTrack(id, 'video', want);
      } catch (_) {
        // No pipeline any more, so not a refusal: the next one gets it.
        if (!identical(_players[id], player) || !player.loaded) return;
        if (player.acceptedVideo == want) player.acceptedVideo = null;
        if (player.wantedVideo == want) {
          player.wantedVideo = player.acceptedVideo;
          if (player.wantedVideo != null) {
            // Does nothing if the earlier one is still applied.
            try {
              await _syncVideo(id, player);
            } catch (e) {
              logMessage(
                'astraplay_webos($id): video track lost: $e',
                urls: player.urls,
              );
            }
          }
        }
        rethrow;
      }
      if (player.loaded) player.appliedVideo = player.acceptedVideo = want;
      return;
    }
    await _releaseWindow(id);
    if (identical(_players[id], player)) await _reloadInto(id, player);
  }

  /// [_restoreWindow] for a caller that must hear about a failure.
  Future<void> _reloadInto(int id, _Player player) async {
    if (!await _restoreWindow(id, player)) {
      throw PlatformException(
        code: 'reload_failed',
        message: 'The video could not be loaded again.',
      );
    }
  }

  /// Unloads the pipeline, waits until it has let go of the window, and
  /// destroys the window. Also for a player that native disposed after an
  /// error: its unload may still be running. Never throws: a failure is logged
  /// and the window is destroyed anyway.
  Future<void> _releaseWindow(int id) async {
    final _Player? player = _players[id];
    if (player == null) return;
    final String? windowId = player.windowId;
    player.windowId = null;
    player.pipelineGone();
    try {
      await _api.unload(id).timeout(unloadTimeout);
    } catch (e) {
      logMessage('astraplay_webos($id): unload failed: $e', urls: player.urls);
    }
    if (windowId != null) {
      try {
        await _windows.dispose(windowId);
      } catch (e) {
        logMessage('astraplay_webos($id): destroying window failed: $e');
      }
    }
    player.revision.value++;
  }

  /// Gives player [id] a new window and reloads its pipeline into it. Never
  /// throws, so one failure does not stop the other players; returns false
  /// when it failed.
  ///
  /// If the window cannot be created, native is only told so with
  /// [failWithoutWindow]: the player then fails with an error. Without it the
  /// caller deals with that.
  Future<bool> _restoreWindow(
    int id,
    _Player player, {
    bool failWithoutWindow = false,
  }) async {
    bool ok = true;
    try {
      String? windowId;
      try {
        windowId = await _windows.create();
      } catch (e) {
        if (!failWithoutWindow) rethrow;
        logMessage('astraplay_webos($id): creating a window failed: $e');
      }
      if (!identical(_players[id], player) || player.failed) {
        // Disposed, or failed, while the window was being created: nothing
        // was loaded into it.
        if (windowId != null) await _windows.dispose(windowId);
        return !player.failed;
      }
      // Without a window, native is told 'invalid': it reports the error to
      // the player, disposes it and fails this call.
      player.windowId = windowId;
      await _api.reload(id, windowId ?? 'invalid');
    } catch (e) {
      ok = false;
      logMessage('astraplay_webos($id): reload failed: $e', urls: player.urls);
    }
    if (identical(_players[id], player)) player.revision.value++;
    return ok;
  }

  /// The platform refused a speed after the call for it had succeeded. Native is
  /// back at [speed], and so must a reload be.
  void _onSpeedRefused(int id, _Player player, double refused, double speed) {
    logMessage('astraplay_webos($id): speed $refused refused, back to $speed');
    Future<void> apply() => _api.setPlaybackSpeed(id, speed);
    // Else a newer one is on its way. It falls back to this one if refused.
    if (identical(player.kept['speed'], player.accepted['speed'])) {
      player.kept['speed'] = apply;
    }
    player.accepted['speed'] = apply;
  }

  /// Native kept the player after a network error and unloaded its pipeline.
  /// Loads it again later, or lets native report the error.
  void _onNetworkError(int id, _Player player, Duration played) {
    final WebosRetryPolicy? retry = player.retry;
    if (played >= _retryProgress) player.retries = 0;
    player.cancelRetry();
    if (retry == null || player.retries >= retry.maxAttempts) {
      unawaited(_giveUp(id));
      return;
    }
    // Sent just before the app was hidden: the resume loads the stream.
    if (_hidden) return;
    player.retries++;
    final String? failedWindow = player.windowId;
    unawaited(
      _serial(() async {
        // A hide or reload queued earlier may have replaced it by now.
        if (failedWindow != null &&
            identical(_players[id], player) &&
            player.windowId == failedWindow) {
          await _releaseWindow(id);
        }
      }),
    );
    late final Timer timer;
    timer = Timer(retry.delayFor(player.retries), () {
      unawaited(
        _serial(() async {
          // Cancelled, or overtaken by another load, while it was queued.
          if (!identical(player.retryTimer, timer)) return;
          player.retryTimer = null;
          if (!identical(_players[id], player) ||
              player.failed ||
              player.windowId != null) {
            return;
          }
          // Native reports a refused load itself, and then knows the player no
          // more. Without a window it was not even asked.
          if (!await _restoreWindow(id, player)) await _giveUp(id);
        }),
      );
    });
    player.retryTimer = timer;
  }

  /// Lets native report the network error it kept, and dispose the player.
  Future<void> _giveUp(int id) async {
    try {
      await _api.giveUp(id);
    } catch (e) {
      logMessage('astraplay_webos($id): giving up failed: $e');
    }
  }

  /// Runs [work] after every lifecycle transition and video selection queued
  /// before it.
  Future<void> _serial(Future<void> Function() work) {
    final Future<void> next = _lifecycleWork.then((_) => work());
    _lifecycleWork = next.catchError((Object e) {
      logMessage('astraplay_webos: queued work failed: $e');
    });
    return next;
  }

  void _onLifecycle(String state) {
    unawaited(_serial(() => _applyLifecycle(state)).catchError((Object _) {}));
  }

  Future<void> _applyLifecycle(String state) async {
    if (state == 'hidden' && !_hidden) {
      _hidden = true;
      for (final _Player player in _players.values) {
        player.cancelRetry();
      }
      await Future.wait(<Future<void>>[
        for (final MapEntry<int, _Player> entry in _players.entries.toList())
          if (!entry.value.failed) _releaseWindow(entry.key),
      ]);
    } else if (state == 'resumed' && _hidden) {
      _hidden = false;
      for (final MapEntry<int, _Player> entry in _players.entries.toList()) {
        if (entry.value.windowId != null || entry.value.failed) continue;
        await _restoreWindow(entry.key, entry.value, failWithoutWindow: true);
      }
    }
  }

  Future<Object?> _onDrmCall(MethodCall call) async {
    if (call.method != 'requestDrmLicense') {
      throw MissingPluginException('not implemented: ${call.method}');
    }
    final Map<Object?, Object?> arguments = call.arguments as Map;
    final WebosLicenseCallback? callback =
        _players[arguments['textureId']]?.license;
    if (callback == null) {
      throw PlatformException(
        code: 'no_license_callback',
        message: 'This player has no licence callback.',
      );
    }
    final Object? challenge = arguments['challenge'];
    final Uint8List bytes = challenge is Uint8List
        ? challenge
        : Uint8List.fromList((challenge as String).codeUnits);
    return callback(bytes);
  }

  static const Map<VideoFormat, String> _formats = <VideoFormat, String>{
    VideoFormat.ss: 'ss',
    VideoFormat.hls: 'hls',
    VideoFormat.dash: 'dash',
    VideoFormat.other: 'other',
  };
}
