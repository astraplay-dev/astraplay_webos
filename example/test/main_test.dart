// The tests put a fake TV under the real backend.
// ignore_for_file: invalid_use_of_internal_member
import 'dart:async';

import 'package:astraplay/astraplay.dart';
import 'package:astraplay_webos/astraplay_webos.dart' show WebosVideoPlayer;
// The real backend over the package's own fakes.
// ignore: implementation_imports
import 'package:astraplay_webos/src/platform.dart';
import 'package:astraplay_webos_example/main.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player/video_player.dart';
// Already resolved through video_player; needed for a fake backend.
// ignore: depend_on_referenced_packages
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import '../../test/fakes.dart';

/// A backend that answers at once, except where a test holds it back.
class _FakeBackend extends VideoPlayerPlatform {
  final Map<int, StreamController<VideoEvent>> _events = {};
  bool sendInitialized = true;
  Completer<void>? loopGate;
  int _next = 0;

  @override
  Future<void> init() async {}

  @override
  Future<int?> createWithOptions(VideoCreationOptions options) async {
    final id = _next++;
    // An async onCancel keeps cancel() inside the test's fake clock.
    _events[id] = StreamController<VideoEvent>(onCancel: () async {});
    return id;
  }

  @override
  Stream<VideoEvent> videoEventsFor(int playerId) {
    final events = _events[playerId]!;
    if (sendInitialized) {
      scheduleMicrotask(
        () => events.add(
          VideoEvent(
            eventType: VideoEventType.initialized,
            duration: const Duration(seconds: 10),
            size: const Size(1920, 1080),
          ),
        ),
      );
    }
    return events.stream;
  }

  @override
  Future<void> dispose(int playerId) async {}
  @override
  Future<void> setLooping(int playerId, bool looping) async => loopGate?.future;
  @override
  Future<void> play(int playerId) async {}
  @override
  Future<void> pause(int playerId) async {}
  @override
  Future<void> setVolume(int playerId, double volume) async {}
  @override
  Future<void> setPlaybackSpeed(int playerId, double speed) async {}
  @override
  Future<void> seekTo(int playerId, Duration position) async {}
  @override
  Future<Duration> getPosition(int playerId) async => Duration.zero;
  @override
  Widget buildViewWithOptions(VideoViewOptions options) => const SizedBox();
}

void main() {
  late _FakeBackend backend;

  setUp(() => VideoPlayerPlatform.instance = backend = _FakeBackend());

  // Back while the player is still starting.
  testWidgets('PlayerPage survives Back before playback has started', (
    t,
  ) async {
    backend.loopGate = Completer<void>();
    await t.pumpWidget(MaterialApp(home: PlayerPage(scenario: scenarios[1])));
    await t.pump();
    await t.pumpWidget(const SizedBox());
    await t.pump();
    backend.loopGate!.complete();
    await t.pump();
    expect(t.takeException(), isNull);
  });

  // On the TV, Back arrives as Escape (or GoBack).
  testWidgets('Back leaves SwitchTest; on the root it is left to the app', (
    t,
  ) async {
    await t.pumpWidget(const ExampleApp());
    await t.pump();
    await t.scrollUntilVisible(find.text('Rapid switch test (30 swaps)'), 200);
    await t.tap(find.text('Rapid switch test (30 swaps)'));
    await t.pumpAndSettle(const Duration(milliseconds: 100));
    expect(find.byType(SwitchTest), findsOneWidget);

    await t.sendKeyEvent(LogicalKeyboardKey.escape);
    await t.pumpAndSettle(const Duration(milliseconds: 100));
    expect(find.byType(SwitchTest), findsNothing);
    expect(find.byType(ScenarioList), findsOneWidget);

    // Nothing to pop: the key is not handled, so the app decides.
    expect(await t.sendKeyEvent(LogicalKeyboardKey.escape), isFalse);
    await t.pump();
    expect(find.byType(ScenarioList), findsOneWidget);
    await t.pump(const Duration(seconds: 2)); // SwitchTest's last delay
  });

  testWidgets('SwitchTest survives Back while a player is initialising', (
    t,
  ) async {
    backend.sendInitialized = false;
    await t.pumpWidget(const MaterialApp(home: SwitchTest()));
    await t.pump();
    await t.pumpWidget(const SizedBox());
    await t.pump(const Duration(seconds: 16));
    expect(t.takeException(), isNull);
  });

  test('the handle shows no duration while live, then the real one', () async {
    final native = FakeNative([]);
    VideoPlayerPlatform.instance = WebosVideoPlayerPlatform.withHost(
      native,
      FakeWindows(native.log),
    );
    final c = VideoPlayerController.networkUrl(Uri.parse('https://a/live'));
    final handle = WebosPlaybackHandle(c);
    expect(handle.duration, Duration.zero);
    Future<void> settle() => Future<void>.delayed(Duration.zero);
    final init = c.initialize();
    while (native.eventsById[1]?.hasListener != true) {
      await settle();
    }
    Future<void> emit(Map<String, Object?> event) async {
      native.eventsById[1]!.add(event);
      await settle();
    }

    await emit({'event': 'initialized', 'live': true});
    await init;
    await c.play();
    await Future<void>.delayed(const Duration(milliseconds: 250));
    expect(handle.duration, Duration.zero);
    expect(handle.position, const Duration(seconds: 7));

    // The controller would show the target as its position.
    await handle.seekTo(const Duration(seconds: 17));
    expect(c.value.position, const Duration(seconds: 7));

    await emit({'event': 'completed'});
    await settle();
    expect(handle.duration, Duration.zero);
    expect(handle.position, Duration.zero);

    await emit({'event': 'streamInfo', 'live': false, 'duration': 600000});
    expect(handle.duration, const Duration(minutes: 10));
    expect(handle.position, const Duration(minutes: 10));
    await handle.seekTo(handle.position - const Duration(seconds: 10));
    expect(native.log.last, 'seek:1:590000');
    await c.dispose();
    // The controller keeps its last values after it is gone: 100 years as the
    // duration.
    expect(handle.duration, Duration.zero);
    expect(handle.position, const Duration(seconds: 590));
  });

  test('the handle reads an ended live stream after dispose', () async {
    final native = FakeNative([]);
    VideoPlayerPlatform.instance = WebosVideoPlayerPlatform.withHost(
      native,
      FakeWindows(native.log),
    );
    final c = VideoPlayerController.networkUrl(Uri.parse('https://a/live'));
    final handle = WebosPlaybackHandle(c);
    Future<void> settle() => Future<void>.delayed(Duration.zero);
    final init = c.initialize();
    while (native.eventsById[1]?.hasListener != true) {
      await settle();
    }
    native.eventsById[1]!.add({'event': 'initialized', 'live': true});
    await init;
    native.eventsById[1]!.add({'event': 'completed'});
    await settle();
    await settle();
    // An ended live stream: the position is 100 years too.
    expect(c.value.position, WebosVideoPlayer.liveDuration);
    await c.dispose();
    expect(handle.duration, Duration.zero);
    expect(handle.position, Duration.zero);
  });

  test('no stream is on a server that refuses a webOS TV', () {
    // media.w3.org answered 403 to a webOS browser's user agent (2026-12-24).
    final hosts = [for (final s in scenarios) Uri.parse(s.url).host];
    expect(hosts, isNot(contains('media.w3.org')));
  });

  test('a stream of your own is listed only when its URL is given', () {
    expect(listedScenarios(url: '', payload: '{}'), scenarios);
    final plain = listedScenarios(url: 'https://a/s.m3u8', payload: '');
    expect(plain.sublist(0, scenarios.length), scenarios);
    expect(plain.last.url, 'https://a/s.m3u8');
    expect(plain.last.httpHeaders, isEmpty);
  });

  testWidgets('a payload reaches the player as it is', (t) async {
    final native = FakeNative([]);
    VideoPlayerPlatform.instance = WebosVideoPlayerPlatform.withHost(
      native,
      FakeWindows(native.log),
    );
    const payload = '{"option":{"transmission":{}}}';
    final scenario = listedScenarios(
      url: 'https://a/s.m3u8?token=1',
      payload: payload,
    ).last;
    await t.pumpWidget(MaterialApp(home: PlayerPage(scenario: scenario)));
    await t.pump();
    await t.pump(const Duration(seconds: 1));
    expect(native.lastCreate!.uri, 'https://a/s.m3u8?token=1');
    expect(native.lastCreate!.httpHeaders, {'payload': payload});
    await t.pumpWidget(const SizedBox());
    await t.pump(const Duration(seconds: 6));
  });

  group('the player menu', () {
    late FakeNative native;

    Future<void> open(
      WidgetTester t, {
      bool live = false,
      bool ready = true,
    }) async {
      native = FakeNative([]);
      VideoPlayerPlatform.instance = WebosVideoPlayerPlatform.withHost(
        native,
        FakeWindows(native.log),
      );
      await t.pumpWidget(
        MaterialApp(
          home: Builder(
            builder: (context) => TextButton(
              autofocus: true,
              onPressed: () => Navigator.of(context).push(
                MaterialPageRoute<void>(
                  builder: (_) => PlayerPage(scenario: scenarios.first),
                ),
              ),
              child: const Text('open'),
            ),
          ),
        ),
      );
      await t.pump();
      await t.sendKeyEvent(LogicalKeyboardKey.enter);
      await t.pump();
      await t.pump(const Duration(seconds: 1));
      if (!ready) return;
      native.eventsById[1]!
        ..add({
          'event': 'initialized',
          'duration': live ? 0 : 60000,
          'live': live,
          'width': 1920,
          'height': 1080,
          'videoTracks': [
            {'height': 360},
            {'height': 720},
          ],
          'audioTracks': [
            {'language': 'en', 'trackId': 0},
          ],
          'subtitleTracks': [
            {'language': 'ar', 'trackId': 0},
          ],
        })
        ..add({'event': 'onLoaded'});
      await t.pump();
      await t.pump(const Duration(milliseconds: 300));
      native.log.clear();
    }

    Future<void> press(
      WidgetTester t,
      LogicalKeyboardKey key, [
      int n = 1,
    ]) async {
      for (int i = 0; i < n; i++) {
        await t.sendKeyEvent(key);
        await t.pump(const Duration(milliseconds: 300));
      }
    }

    testWidgets('the remote opens it, picks a quality and closes it', (
      t,
    ) async {
      await open(t);
      await press(t, LogicalKeyboardKey.arrowDown, 2);
      expect(find.text('Quality'), findsOneWidget);
      await press(t, LogicalKeyboardKey.arrowDown, 2);
      await press(t, LogicalKeyboardKey.enter);
      expect(native.log, contains('track:1:video:1'));
      expect(find.textContaining('done'), findsOneWidget);

      await press(t, LogicalKeyboardKey.escape);
      expect(find.text('Quality'), findsNothing);
      expect(find.byType(PlayerPage), findsOneWidget);
      await press(t, LogicalKeyboardKey.escape, 2);
      await t.pump(const Duration(seconds: 1));
      expect(find.byType(PlayerPage), findsNothing);
      await t.pump(const Duration(seconds: 6));
    });

    testWidgets('it covers every feature', (t) async {
      await open(t);
      final menu = t
          .widget<TvPlayerControls>(find.byType(TvPlayerControls))
          .menu;
      Future<void> pick(String section, String option) async {
        final s = menu.firstWhere((s) => s.id == section);
        await s.onSelect(s.options.firstWhere((o) => o.id == option));
        await t.pump();
      }

      await pick('subtitles', 'track 0');
      await pick('subtitles', 'sample.smi');
      await pick('subtitles', 'external');
      await pick('colour', 'red');
      await pick('size', '4');
      await pick('position', '-2');
      await pick('delay', '2000');
      await pick('audio', '0');
      await pick('speed', '1.5');
      expect(native.log, [
        'track:1:text:0',
        'subs:1:true',
        matches(r'^source=file:///.*assets/sample\.smi\(UTF-8\):1$'),
        'subs:1:true',
        'track:1:externalText:0',
        'red:1',
        'size=4:1',
        'position=-2:1',
        'sync:1:2000',
        'track:1:audio:0',
        'speed:1:1.5',
      ]);
      await t.pumpWidget(const SizedBox());
      await t.pump(const Duration(seconds: 6));
    });

    testWidgets('it turns the event log on, also before the video is ready', (
      t,
    ) async {
      await open(t, ready: false);
      for (final option in ['on', 'off']) {
        PlayerMenuSection section() => t
            .widget<TvPlayerControls>(find.byType(TvPlayerControls))
            .menu
            .firstWhere((s) => s.id == 'log');
        final s = section();
        await s.onSelect(s.options.firstWhere((o) => o.id == option));
        await t.pump();
        expect(native.verbose.last, option == 'on');
        expect(section().selectedId, option);
        expect(find.textContaining('Event log'), findsOneWidget);
      }
      await t.pumpWidget(const SizedBox());
      await t.pump(const Duration(seconds: 6));
    });

    testWidgets('a refused speed is shown and does not break play', (t) async {
      await open(t);
      native.refusedSpeeds.add(1.5);
      final controls = t.widget<TvPlayerControls>(
        find.byType(TvPlayerControls),
      );
      final s = controls.menu.firstWhere((s) => s.id == 'speed');
      await s.onSelect(s.options.firstWhere((o) => o.id == '1.5'));
      await t.pump();
      expect(find.textContaining('speed_failed'), findsOneWidget);
      await controls.handle.pause();
      await controls.handle.play();
      expect(native.log.last, 'speed:1:1.0');
      await t.pumpWidget(const SizedBox());
      await t.pump(const Duration(seconds: 6));
    });

    testWidgets('the load options open the video again', (t) async {
      await open(t);
      for (final option in ['start', 'retry']) {
        final menu = t
            .widget<TvPlayerControls>(find.byType(TvPlayerControls).last)
            .menu;
        final s = menu.firstWhere((s) => s.id == 'load');
        await s.onSelect(s.options.firstWhere((o) => o.id == option));
        await t.pump();
        await t.pump(const Duration(seconds: 1));
      }
      expect(native.lastCreate!.startPosition, const Duration(minutes: 2));
      expect(native.lastCreate!.retryNetworkErrors, isTrue);
      expect(find.byType(PlayerPage), findsOneWidget);
      await t.pumpWidget(const SizedBox());
      await t.pump(const Duration(seconds: 6));
    });

    testWidgets('a live stream can jump to live', (t) async {
      await open(t, live: true);
      await press(t, LogicalKeyboardKey.arrowDown, 2);
      expect(find.text('Jump to live'), findsOneWidget);
      await press(t, LogicalKeyboardKey.enter);
      expect(native.log, contains('reload:1:w2'));
      await t.pumpWidget(const SizedBox());
      await t.pump(const Duration(seconds: 6));
    });
  });
}
