import 'dart:async';

import 'package:astraplay_webos/src/native_api.dart';
import 'package:astraplay_webos/src/subtitle_style.dart';
import 'package:astraplay_webos/src/window_host.dart';
import 'package:flutter/services.dart';

/// Records native calls in [log]; tests push events through [eventsById].
class FakeNative implements NativeApi {
  FakeNative(this.log);

  final List<String> log;
  final Map<int, StreamController<Object?>> eventsById = {};
  final StreamController<String> lifecycle =
      StreamController<String>.broadcast();

  /// When set, dispose waits for it (simulates a slow unload).
  Completer<void>? disposeGate;

  /// When false, unload never replies.
  bool unloadReplies = true;

  /// When set, unload and a failed player's dispose reply after it: native
  /// waits until the platform has confirmed the unload.
  Completer<void>? unloadGate;

  /// When set, unload throws it.
  Object? unloadError;
  CreateRequest? lastCreate;

  /// When set, create throws it.
  Object? createError;
  int _next = 1;

  /// What setVerboseLogging was given.
  final List<bool> verbose = <bool>[];

  /// When set, setVerboseLogging answers after it.
  Completer<void>? verboseGate;

  /// When set, setVerboseLogging throws it.
  Object? verboseError;

  @override
  Future<void> setVerboseLogging(bool enabled) async {
    verbose.add(enabled);
    await verboseGate?.future;
    if (verboseError != null) throw verboseError!;
  }

  @override
  Future<void> initialize() async => log.add('init');

  @override
  Future<int> create(CreateRequest request) async {
    lastCreate = request;
    if (createError != null) throw createError!;
    final id = _next++;
    eventsById[id] = StreamController<Object?>.broadcast();
    log.add('create:$id:${request.windowId}');
    return id;
  }

  /// Players native already disposed itself, after an error.
  final Set<int> selfDisposed = <int>{};

  /// What native `OnError` does: emit `onError` and the error to the live
  /// sink, then dispose the player (pipeline unloaded, sink gone).
  void failNatively(int id, String code, String message) {
    eventsById[id]!
      ..add({'event': 'onError'})
      ..addError(PlatformException(code: code, message: message));
    selfDisposed.add(id);
    log.add('native.selfDisposed:$id');
  }

  @override
  Future<void> dispose(int id) async {
    if (selfDisposed.contains(id)) {
      // At once if native no longer knows the id.
      await unloadGate?.future;
      log.add('native.dispose:$id:unknown');
      return;
    }
    log.add('native.dispose:$id');
    await disposeGate?.future;
    log.add('native.disposed:$id');
  }

  @override
  Future<void> setLooping(int id, bool looping) async =>
      log.add('loop:$id:$looping');
  @override
  Future<void> play(int id) async => log.add('play:$id');
  @override
  Future<void> pause(int id) async => log.add('pause:$id');
  @override
  Future<void> seekTo(int id, Duration position) async =>
      log.add('seek:$id:${position.inMilliseconds}');
  @override
  Future<Duration> position(int id) async => positionNow();

  /// What [position] returns.
  Duration Function() positionNow = () => const Duration(seconds: 7);
  @override
  Future<void> setPlaybackSpeed(int id, double speed) async {
    log.add('speed:$id:$speed');
    await speedGate?.future;
    if (refusedSpeeds.contains(speed)) {
      throw PlatformException(code: 'speed_failed', message: '$speed');
    }
  }

  /// When set, setPlaybackSpeed waits for it.
  Completer<void>? speedGate;

  /// Speeds the platform refuses.
  final Set<double> refusedSpeeds = <double>{};

  /// When set, selectTrack waits for it.
  Completer<void>? selectGate;

  /// When set, selectTrack throws it (the platform refused the track).
  Object? selectError;

  /// The one video track the platform refuses, if any.
  int? refusedVideo;

  @override
  Future<void> selectTrack(int id, String type, int index) async {
    log.add('track:$id:$type:$index');
    await selectGate?.future;
    if (selectError != null) throw selectError!;
    if ((type == 'video' && index == refusedVideo) ||
        refusedSubtitles.contains('$type:$index')) {
      throw PlatformException(code: 'select_failed', message: '$type:$index');
    }
  }

  @override
  Future<void> setSubtitleEnabled(int id, bool enabled) async =>
      log.add('subs:$id:$enabled');
  @override
  Future<void> setSubtitleSync(int id, int offsetMs) async =>
      log.add('sync:$id:$offsetMs');

  /// Subtitle values the platform refuses, as they appear in [log].
  final Set<String> refusedSubtitles = <String>{};

  /// When set, the subtitle style and source calls wait for it.
  Completer<void>? subtitleGate;

  Future<void> _subtitle(int id, String what) async {
    log.add('$what:$id');
    await subtitleGate?.future;
    if (refusedSubtitles.contains(what)) {
      throw PlatformException(code: 'subtitle_failed', message: what);
    }
  }

  @override
  Future<void> setSubtitleStyle(int id, WebosSubtitleStyle style) => _subtitle(
    id,
    [
      ?style.color?.name,
      if (style.fontSize != null) 'size=${style.fontSize}',
      if (style.position != null) 'position=${style.position}',
      ?style.encoding?.value,
    ].join('+'),
  );

  @override
  Future<void> setSubtitleSource(
    int id,
    String url,
    String? preferredEncodings,
  ) => _subtitle(id, 'source=$url($preferredEncodings)');

  @override
  Future<void> unload(int id) async {
    log.add('unload:$id');
    if (unloadError != null) throw unloadError!;
    // Only says that the pipeline takes no more calls.
    if (!selfDisposed.contains(id)) {
      eventsById[id]!.add({'event': 'onUnloaded'});
    }
    if (!unloadReplies) await Completer<void>().future;
    await unloadGate?.future;
    log.add('unloaded:$id');
  }

  /// What native does on a network error when retrying is on: it keeps the
  /// player and unloads the pipeline.
  /// [played] is how long it had played since its last load or seek, in ms.
  void failNetwork(int id, {int played = 0}) => eventsById[id]!
    ..add({'event': 'bufferingStart'})
    ..add({'event': 'networkError', 'played': played})
    ..add({'event': 'onUnloaded'});

  @override
  Future<void> giveUp(int id) async {
    log.add('giveUp:$id');
    if (selfDisposed.contains(id)) return;
    eventsById[id]!.add({'event': 'bufferingEnd'});
    failNatively(id, '300', '300 net');
  }

  /// When true, reload fails the way a refused `NDL_MediaLoadWithOption` does.
  bool reloadFails = false;

  /// Like native: a refused load ends the buffering state, sends the error,
  /// disposes the player and fails the call. An unknown player only fails it.
  @override
  Future<void> reload(int id, String windowId) async {
    log.add('reload:$id:$windowId');
    if (!selfDisposed.contains(id)) {
      if (!reloadFails && windowId != 'invalid') return;
      eventsById[id]!.add({'event': 'bufferingEnd'});
      failNatively(id, '-3', '-3 load failed');
    }
    throw PlatformException(code: 'reload_failed');
  }

  @override
  Stream<Object?> events(int id) => eventsById[id]!.stream;
  @override
  Stream<String> appLifecycle() => lifecycle.stream;
}

/// Hands out window ids w1, w2, ... and records disposals and resizes.
class FakeWindows implements WindowHost {
  FakeWindows(this.log);

  final List<String> log;
  int _n = 0;

  /// When set, create waits for it.
  Completer<void>? createGate;

  /// When set, the next create throws it.
  Object? createError;

  /// When true, create returns no window id.
  bool createReturnsNull = false;

  /// When set, dispose throws it.
  Object? disposeError;

  /// When set, every resize throws it (after logging the attempt).
  Object? resizeError;

  @override
  Future<String?> create() async {
    await createGate?.future;
    final Object? error = createError;
    createError = null;
    if (error != null) throw error;
    if (createReturnsNull) return null;
    return 'w${++_n}';
  }

  @override
  Future<void> dispose(String windowId) async {
    if (disposeError != null) throw disposeError!;
    log.add('window.dispose:$windowId');
  }

  @override
  Future<void> resize(String windowId, Size source, Rect destination) async {
    _logResize(windowId, source, destination);
    if (resizeError != null) throw resizeError!;
  }

  void _logResize(String windowId, Size source, Rect destination) => log.add(
    'resize:$windowId:${source.width.round()}x${source.height.round()}'
    '->${destination.left.round()},${destination.top.round()},'
    '${destination.width.round()}x${destination.height.round()}',
  );
}
