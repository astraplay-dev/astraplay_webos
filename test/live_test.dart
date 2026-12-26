import 'package:astraplay_webos/astraplay_webos.dart';
import 'package:astraplay_webos/src/events.dart';
import 'package:astraplay_webos/src/messages.g.dart';
import 'package:astraplay_webos/src/native_api.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player/video_player.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'fakes.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();
  late List<String> log;
  late FakeNative native;
  late WebosVideoPlayerPlatform p;

  setUp(() async {
    log = [];
    native = FakeNative(log);
    p = WebosVideoPlayerPlatform.withHost(native, FakeWindows(log));
    await p.init();
  });

  Future<void> settle() => Future<void>.delayed(Duration.zero);

  Future<void> emit(int id, Map<String, Object?> event) async {
    native.eventsById[id]!.add(event);
    await settle();
  }

  Future<int> start({bool live = true, bool? seekable = true}) async {
    final int id = (await p.createWithOptions(
      VideoCreationOptions(
        dataSource: DataSource(
          sourceType: DataSourceType.network,
          uri: 'https://a/v.m3u8',
        ),
        viewType: VideoViewType.platformView,
      ),
    ))!;
    p.videoEventsFor(id).listen((_) {}, onError: (Object _) {});
    await emit(id, {
      'event': 'initialized',
      'duration': live ? 0 : 60000,
      'live': live,
      'seekable': ?seekable,
    });
    await emit(id, {'event': 'onLoaded'});
    log.clear();
    return id;
  }

  Matcher stateError(String text) => throwsA(
    isA<StateError>().having((e) => e.message, 'message', contains(text)),
  );

  test('the events carry what the platform said, and null for the rest', () {
    final all = parseNativeEvent({
      'event': 'initialized',
      'live': true,
      'seekable': false,
    });
    expect(all.stream, (live: true, seekable: false, duration: null));
    expect(all.video.duration, WebosVideoPlayer.liveDuration);
    final none = parseNativeEvent({'event': 'initialized', 'live': false});
    expect(none.stream, (live: false, seekable: null, duration: null));
    final later = parseNativeEvent({
      'event': 'streamInfo',
      'live': false,
      'seekable': true,
      'duration': 5000,
    });
    expect(later.stream, (
      live: false,
      seekable: true,
      duration: const Duration(seconds: 5),
    ));
    expect(later.video.eventType, VideoEventType.unknown);
    expect(parseNativeEvent({'event': 'completed'}).stream, isNull);
  });

  test('isLive and isSeekable', () async {
    final live = await start();
    expect(p.isLive(live), isTrue);
    expect(p.isSeekable(live), isTrue);
    final video = await start(live: false, seekable: null);
    expect(p.isLive(video), isFalse);
    expect(p.isSeekable(video), isNull);
    expect(p.isLive(99), isFalse);
    expect(p.isSeekable(99), isNull);
  });

  test('a live stream that has ended is not live any more', () async {
    final id = await start();
    await emit(id, {'event': 'streamInfo', 'live': false, 'seekable': true});
    expect(p.isLive(id), isFalse);
    await p.seekTo(id, const Duration(seconds: 5));
    expect(log, ['seek:$id:5000']);
  });

  test('duration: null while live or unknown, else what native said', () async {
    final id = await start();
    expect(p.duration(id), isNull);
    Future<void> info(Map<String, Object?> more) =>
        emit(id, {'event': 'streamInfo', 'live': false, ...more});
    await info({'duration': 600000});
    expect(p.duration(id), const Duration(minutes: 10));
    await info({'duration': 660000});
    expect(p.duration(id), const Duration(minutes: 11));
    await info({'live': true});
    expect(p.duration(id), isNull);
    final video = await start(live: false);
    expect(p.duration(video), const Duration(minutes: 1));
    expect(p.duration(99), isNull);
  });

  group('seekToLiveEdge', () {
    test('loads the stream again and keeps what the app chose', () async {
      final id = await start();
      await p.setPlaybackSpeed(id, 1.5);
      await p.setSubtitleEnabled(id, true);
      log.clear();
      await p.seekToLiveEdge(id);
      expect(log, [
        'unload:$id',
        'unloaded:$id',
        'window.dispose:w1',
        'reload:$id:w2',
      ]);
      log.clear();
      await emit(id, {'event': 'onLoaded'});
      expect(log, ['speed:$id:1.5', 'subs:$id:true']);
    });

    test('called twice, loads once', () async {
      final id = await start();
      await Future.wait([p.seekToLiveEdge(id), p.seekToLiveEdge(id)]);
      expect(log.where((l) => l.startsWith('reload:')), hasLength(1));
    });

    test('while hidden leaves the load to the return', () async {
      final id = await start();
      native.lifecycle.add('hidden');
      await settle();
      log.clear();
      await p.seekToLiveEdge(id);
      expect(log, isEmpty);
      native.lifecycle.add('resumed');
      await settle();
      expect(log, ['reload:$id:w2']);
    });

    test('fails when the stream cannot be loaded again', () async {
      final id = await start();
      native.reloadFails = true;
      await expectLater(
        p.seekToLiveEdge(id),
        throwsA(isA<PlatformException>()),
      );
      await settle(); // The error event.
      await expectLater(p.seekToLiveEdge(id), stateError('failed'));
    });

    test('fails when the stream is not live', () async {
      final video = await start(live: false);
      for (final id in [video, 99]) {
        await expectLater(p.seekToLiveEdge(id), stateError('not live'));
      }
      expect(log, isEmpty);
    });
  });

  group('the stock controller', () {
    /// A live stream that has played for a few polls.
    Future<VideoPlayerController> play() async {
      VideoPlayerPlatform.instance = p;
      final c = VideoPlayerController.networkUrl(Uri.parse('https://a/live'));
      addTearDown(c.dispose);
      final init = c.initialize();
      while (native.eventsById[1]?.hasListener != true) {
        await settle();
      }
      await emit(1, {'event': 'initialized', 'duration': 0, 'live': true});
      await init;
      final clock = Stopwatch()..start();
      native.positionNow = () => clock.elapsed + const Duration(hours: 1);
      await c.play();
      return c;
    }

    Future<void> polls(int n) =>
        Future<void>.delayed(Duration(milliseconds: 100 * n + 50));
    Iterable<String> seeks() => log.where((l) => l.startsWith('seek:'));

    test('plays a live stream: position advances, not completed', () async {
      final c = await play();
      expect(c.value.isInitialized, isTrue);
      expect(c.value.duration, WebosVideoPlayer.liveDuration);
      Duration last = const Duration(hours: 1);
      for (int i = 0; i < 4; i++) {
        await polls(1);
        expect(c.value.isCompleted, isFalse);
        expect(c.value.position, greaterThan(last));
        last = c.value.position;
      }
      expect(seeks(), isEmpty);
      await c.seekTo(const Duration(minutes: 5));
      await polls(1);
      expect(c.value.position, greaterThan(last));
      expect(seeks(), isEmpty);
    });

    test('completes when it ends; play goes on without a seek', () async {
      final c = await play();
      await polls(2);
      await emit(1, {'event': 'completed'});
      await polls(1);
      expect(c.value.isCompleted, isTrue);
      expect(c.value.isPlaying, isFalse);
      await c.seekTo(const Duration(seconds: 100));
      expect(seeks(), isEmpty);
      log.clear();
      await c.play();
      expect(log, contains('play:1'));
      await polls(1);
      expect(c.value.isCompleted, isFalse);
      expect(seeks(), isEmpty);
    });

    test('ended as live, then loaded again as a video: seeks', () async {
      final c = await play();
      await emit(1, {'event': 'completed'});
      await emit(1, {'event': 'streamInfo', 'live': false});
      await c.seekTo(const Duration(seconds: 100));
      expect(seeks(), ['seek:1:100000']);
    });

    test('not live any more: seeks reach their target, and only real ones '
        'are sent', () async {
      final c = await play();
      await polls(1);
      // Also what a duration that comes late leads to.
      await emit(1, {'event': 'streamInfo', 'live': false, 'seekable': true});
      await c.seekTo(const Duration(seconds: 100));
      expect(seeks(), ['seek:1:100000']);
      await emit(1, {'event': 'completed'}); // Seeks to the duration.
      await polls(1);
      expect(c.value.isCompleted, isTrue);
      expect(seeks(), ['seek:1:100000']);
      await c.play(); // From the start again, as for any video.
      expect(seeks(), ['seek:1:100000', 'seek:1:0']);
    });

    Future<void> rewind(VideoPlayerController c) =>
        c.seekTo(c.value.position - const Duration(seconds: 10));
    const Map<String, Object?> ended = {
      'event': 'streamInfo',
      'live': false,
      'duration': 600000,
    };

    test('a late duration, the end, then a rewind: not past the end', () async {
      final c = await play();
      await emit(1, ended);
      await emit(1, {'event': 'completed'});
      await polls(1);
      expect(c.value.position, WebosVideoPlayer.liveDuration);
      expect(seeks(), isEmpty);
      await rewind(c);
      expect(seeks(), ['seek:1:600000']);
      expect(c.value.duration, WebosVideoPlayer.liveDuration);
      expect(p.duration(1), const Duration(minutes: 10));
    });

    test(
      'the end, Home, back with a duration, then a rewind: the same',
      () async {
        final c = await play();
        await emit(1, {'event': 'onLoaded'});
        await emit(1, {'event': 'completed'});
        await polls(1);
        for (final state in ['hidden', 'resumed']) {
          native.lifecycle.add(state);
          await polls(1);
        }
        expect(log, contains('reload:1:w2'));
        await rewind(c); // Still live: nothing is sent.
        expect(seeks(), isEmpty);
        await emit(1, ended);
        await rewind(c);
        expect(seeks(), ['seek:1:600000']);
      },
    );
  });

  test('low delay mode reaches the native plugin', () async {
    p.sources.set('u', const WebosSourceOptions(lowDelayMode: true));
    final options = VideoCreationOptions(
      dataSource: DataSource(sourceType: DataSourceType.network, uri: 'u'),
      viewType: VideoViewType.platformView,
    );
    await p.createWithOptions(options);
    expect(native.lastCreate!.lowDelayMode, isTrue);
    await p.createWithOptions(options);
    expect(native.lastCreate!.lowDelayMode, isFalse);

    const String channel =
        'dev.flutter.pigeon.astraplay_webos.WebOsVideoPlayerApi.create';
    Object? sent;
    final messenger =
        TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger;
    messenger.setMockMessageHandler(channel, (data) async {
      sent = WebOsVideoPlayerApi.pigeonChannelCodec.decodeMessage(data);
      return WebOsVideoPlayerApi.pigeonChannelCodec.encodeMessage(<Object?>[
        TextureMessage(textureId: 1),
      ]);
    });
    addTearDown(() => messenger.setMockMessageHandler(channel, null));
    await PigeonNativeApi().create(
      const CreateRequest(windowId: 'w', uri: 'u', lowDelayMode: true),
    );
    final message = (sent! as List<Object?>).single! as CreateMessage;
    expect(message.lowDelayMode, isTrue);
  });
}
