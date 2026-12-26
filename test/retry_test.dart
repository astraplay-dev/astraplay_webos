import 'dart:async';

import 'package:astraplay_webos/src/platform.dart';
import 'package:astraplay_webos/src/source_options.dart';
import 'package:fake_async/fake_async.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'fakes.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  late FakeAsync async;
  late List<String> log;
  late FakeNative native;
  late FakeWindows windows;
  late WebosVideoPlayerPlatform p;
  late List<VideoEventType> events;
  late List<Object> errors;
  late int id;

  void settle() => async.elapse(Duration.zero);
  int count(String prefix) => log.where((l) => l.startsWith(prefix)).length;
  void emit(Map<String, Object?> event) {
    native.eventsById[id]!.add(event);
    settle();
  }

  void fail([int played = 0]) {
    native.failNetwork(id, played: played);
    settle();
  }

  /// Runs [body] with a player that retries twice, after 2 s and 4 s.
  void run(
    void Function() body, {
    WebosRetryPolicy? retry = const WebosRetryPolicy(maxAttempts: 2),
    bool loaded = true,
  }) => fakeAsync((FakeAsync a) {
    async = a;
    log = [];
    events = [];
    errors = [];
    native = FakeNative(log);
    windows = FakeWindows(log);
    p = WebosVideoPlayerPlatform.withHost(native, windows);
    unawaited(p.init());
    p.sources.set('u', WebosSourceOptions(retry: retry));
    unawaited(
      p
          .createWithOptions(
            VideoCreationOptions(
              dataSource: DataSource(
                sourceType: DataSourceType.network,
                uri: 'u',
              ),
              viewType: VideoViewType.platformView,
            ),
          )
          .then((int? value) => id = value!),
    );
    settle();
    p
        .videoEventsFor(id)
        .listen((e) => events.add(e.eventType), onError: errors.add);
    if (loaded) {
      emit({
        'event': 'initialized',
        'duration': 1000,
        'audioTracks': [
          {'language': 'en'},
          {'language': 'ar'},
        ],
        'videoTracks': [
          {'height': 360},
          {'height': 1080},
        ],
      });
      emit({'event': 'onLoaded'});
    }
    body();
    async.elapse(const Duration(minutes: 5)); // Nothing may be left to come.
    expect(async.pendingTimers, isEmpty);
  });

  test('off by default; native is told when it is on', () {
    run(() => expect(native.lastCreate!.retryNetworkErrors, isTrue));
    run(
      () => expect(native.lastCreate!.retryNetworkErrors, isFalse),
      retry: null,
    );
  });

  test('a network error loads again after the delay, without an error', () {
    run(() {
      log.clear();
      native.unloadGate = Completer<void>();
      fail();
      expect(log, ['unload:$id']); // The window waits for the unload.
      native.unloadGate!.complete();
      settle();
      expect(log, ['unload:$id', 'unloaded:$id', 'window.dispose:w1']);
      async.elapse(const Duration(milliseconds: 1999));
      expect(count('reload:'), 0);
      async.elapse(const Duration(milliseconds: 1));
      expect(log.last, 'reload:$id:w2');
      expect(errors, isEmpty);
      expect(events.last, VideoEventType.unknown);
      expect(events, contains(VideoEventType.bufferingStart));
      expect(p.hasWindow(id), isTrue);
    });
  });

  test('a slow unload does not let the reload overtake it', () {
    run(() {
      native.unloadGate = Completer<void>();
      fail();
      async.elapse(const Duration(milliseconds: 2900));
      expect(count('reload:'), 0);
      native.unloadGate!.complete();
      settle();
      expect(log, containsAllInOrder(['window.dispose:w1', 'reload:$id:w2']));
    });
  });

  test('everything the app set is applied again', () {
    run(() {
      unawaited(p.setPlaybackSpeed(id, 1.5));
      unawaited(p.selectAudioTrack(id, '1'));
      unawaited(
        p.selectVideoTrack(id, const VideoTrack(id: '1', isSelected: false)),
      );
      settle();
      fail();
      async.elapse(const Duration(seconds: 2));
      log.clear();
      emit({'event': 'onLoaded'});
      expect(log, ['speed:$id:1.5', 'track:$id:audio:1', 'track:$id:video:1']);
    });
  });

  test('the first load is retried too', () {
    run(() {
      fail();
      async.elapse(const Duration(seconds: 2));
      expect(log.last, 'reload:$id:w2');
      emit({'event': 'initialized', 'duration': 1});
      expect(events.last, VideoEventType.initialized);
      expect(errors, isEmpty);
    }, loaded: false);
  });

  test('the wait doubles; then the error is reported once', () {
    run(() {
      fail();
      async.elapse(const Duration(seconds: 2));
      expect(count('reload:'), 1);
      fail();
      async.elapse(const Duration(milliseconds: 3999));
      expect(count('reload:'), 1);
      async.elapse(const Duration(milliseconds: 1));
      expect(count('reload:'), 2);
      expect(errors, isEmpty);
      fail();
      expect(errors, hasLength(1));
      expect((errors.single as PlatformException).message, '300 net');
      expect(events.contains(VideoEventType.bufferingEnd), isTrue);
      expect(p.hasWindow(id), isFalse);
      expect(count('window.dispose:'), 3);
      async.elapse(const Duration(minutes: 1));
      expect(count('reload:'), 2);
      expect(count('giveUp:'), 1);
    });
  });

  test('the count starts over once it played for 10 s in one go', () {
    run(() {
      for (final played in [0, 9999, 10000, 0, 60000, 9999]) {
        fail(played);
        expect(errors, isEmpty, reason: '$played');
        async.elapse(const Duration(seconds: 4));
      }
      fail(9999);
      expect(errors, hasLength(1));
    });
  });

  test('dispose cancels it', () {
    run(() {
      fail();
      unawaited(p.dispose(id));
      async.elapse(const Duration(minutes: 1));
      expect(count('reload:'), 0);
      expect(count('window.dispose:'), 1);
    });
  });

  test('dispose while the retry makes its window', () {
    run(() {
      fail();
      windows.createGate = Completer<void>();
      async.elapse(const Duration(seconds: 2));
      unawaited(p.dispose(id));
      settle();
      windows.createGate!.complete();
      settle();
      expect(count('reload:'), 0);
      expect(count('window.dispose:w2'), 1);
      expect(count('giveUp:'), 0);
    });
  });

  test('hide cancels it; the resume loads once', () {
    run(() {
      fail();
      native.lifecycle.add('hidden');
      async.elapse(const Duration(minutes: 1));
      expect(count('reload:'), 0);
      native.lifecycle.add('resumed');
      settle();
      expect(count('reload:'), 1);
      async.elapse(const Duration(minutes: 1));
      expect(count('reload:'), 1);
    });
  });

  test('hide and resume before the delay is over: still one load', () {
    run(() {
      fail();
      native.lifecycle
        ..add('hidden')
        ..add('resumed');
      async.elapse(const Duration(minutes: 1));
      expect(count('reload:'), 1);
    });
  });

  test('an error that arrives while hidden starts nothing', () {
    run(() {
      native.unloadGate = Completer<void>();
      native.lifecycle.add('hidden');
      settle();
      fail();
      async.elapse(const Duration(seconds: 3));
      native.unloadGate!.complete();
      async.elapse(const Duration(minutes: 1));
      expect(count('reload:'), 0);
      expect(p.hasWindow(id), isFalse);
    });
  });

  test('a refused retry reload reports its own error', () {
    run(() {
      fail();
      native.reloadFails = true;
      async.elapse(const Duration(seconds: 2));
      expect(errors, hasLength(1));
      expect((errors.single as PlatformException).code, '-3');
      expect(count('window.dispose:'), 2);
      expect(p.hasWindow(id), isFalse);
    });
  });

  test('a retry that gets no window reports the network error', () {
    run(() {
      fail();
      windows.createError = PlatformException(code: 'x');
      async.elapse(const Duration(seconds: 2));
      expect(errors, hasLength(1));
      expect((errors.single as PlatformException).message, '300 net');
    });
  });

  test('auto chosen during the wait loads now, and only once', () {
    run(() {
      unawaited(
        p.selectVideoTrack(id, const VideoTrack(id: '1', isSelected: false)),
      );
      settle();
      fail();
      unawaited(p.selectVideoTrack(id, null));
      settle();
      expect(count('reload:'), 1);
      async.elapse(const Duration(minutes: 1));
      expect(count('reload:'), 1);
      expect(count('window.dispose:'), 1);
    });
  });

  test('a reload that was already queued is not undone', () {
    run(() {
      native.selectGate = Completer<void>();
      unawaited(
        p.selectVideoTrack(id, const VideoTrack(id: '1', isSelected: false)),
      );
      settle(); // Keeps the queue busy.
      native.lifecycle
        ..add('hidden')
        ..add('resumed');
      settle();
      fail(); // Of the old pipeline; hide and resume still wait.
      native.selectGate!.complete();
      async.elapse(const Duration(minutes: 1));
      expect(count('reload:'), 1);
      expect(log.last, isNot(startsWith('window.dispose:w2')));
      expect(p.hasWindow(id), isTrue);
    });
  });

  test('two players retry on their own', () {
    run(() {
      p.sources.set(
        'u',
        const WebosSourceOptions(retry: WebosRetryPolicy(maxAttempts: 1)),
      );
      late int other;
      unawaited(
        p
            .createWithOptions(
              VideoCreationOptions(
                dataSource: DataSource(
                  sourceType: DataSourceType.network,
                  uri: 'u',
                ),
                viewType: VideoViewType.platformView,
              ),
            )
            .then((int? value) => other = value!),
      );
      settle();
      p.videoEventsFor(other).listen((_) {}, onError: (_) {});
      fail();
      async.elapse(const Duration(seconds: 2));
      expect(count('reload:$id:'), 1);
      expect(count('unload:$other'), 0);
    });
  });
}
