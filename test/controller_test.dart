// What an app sees through the stock VideoPlayerController.
import 'dart:async';

import 'package:astraplay_webos/astraplay_webos.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player/video_player.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'fakes.dart';

const String _url = 'https://a/v.m3u8';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();
  late List<String> log;
  late FakeNative native;
  late FakeWindows windows;

  setUp(() {
    log = [];
    native = FakeNative(log);
    windows = FakeWindows(log);
    VideoPlayerPlatform.instance = WebosVideoPlayerPlatform.withHost(
      native,
      windows,
    );
  });

  Future<void> settle() async {
    for (int i = 0; i < 5; i++) {
      await Future<void>.delayed(Duration.zero);
    }
  }

  /// A controller that is loaded; [initialized] is added to native's event.
  Future<VideoPlayerController> start({
    String url = _url,
    Map<String, Object?> initialized = const {},
  }) async {
    final c = VideoPlayerController.networkUrl(Uri.parse(url));
    final int id = native.eventsById.length + 1;
    final Future<void> done = c.initialize();
    while (native.eventsById[id]?.hasListener != true) {
      await settle();
    }
    native.eventsById[id]!
      ..add({
        'event': 'initialized',
        'duration': 60000,
        'width': 1920,
        'height': 1080,
        ...initialized,
      })
      ..add({'event': 'onLoaded'});
    await done;
    await settle();
    return c;
  }

  WebosSourceOptions drm(WebosLicenseCallback callback) => WebosSourceOptions(
    drm: WebosDrmConfig(
      scheme: WebosDrmScheme.widevine,
      licenseCallback: callback,
    ),
  );

  /// Native asks for a licence. Returns what it gets back.
  Future<Object?> challenge(int textureId) async {
    const codec = StandardMethodCodec();
    final reply = Completer<ByteData?>();
    TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger
        .handlePlatformMessage(
          'dev.flutter.video_player_drm.drm',
          codec.encodeMethodCall(
            MethodCall('requestDrmLicense', {
              'challenge': Uint8List.fromList([1]),
              'sessionId': 's',
              'textureId': textureId,
            }),
          ),
          reply.complete,
        );
    return codec.decodeEnvelope((await reply.future)!);
  }

  // Uri.parse changes these, and the controller only ever sees the result.
  for (final String url in [
    'https://a/v.m3u8?sig=a%2fb',
    'https://CDN.Example.COM/v.m3u8',
    'https://a/v.m3u8?t=1|2',
    'https://a/my video.m3u8',
    'https://a/%7Euser/v.m3u8',
    'https://a:443/v.m3u8',
  ]) {
    test('options of $url reach its player', () async {
      WebosVideoPlayer.configureSource(
        url,
        const WebosSourceOptions(startPosition: Duration(minutes: 1)),
      );
      await start(url: url);
      expect(native.lastCreate!.startPosition, const Duration(minutes: 1));
      await start(url: url);
      expect(native.lastCreate!.startPosition, isNull);
    });
  }

  test('two DRM players: each challenge gets its own licence', () async {
    WebosVideoPlayer.configureSource(
      'https://a/1',
      drm((c) async => Uint8List.fromList([11])),
    );
    WebosVideoPlayer.configureSource(
      'https://a/2',
      drm((c) async => Uint8List.fromList([22])),
    );
    final first = await start(url: 'https://a/1');
    final second = await start(url: 'https://a/2');
    expect(await challenge(1), [11]);
    expect(await challenge(2), [22]);
    await second.dispose();
    expect(await challenge(1), [11]);
    await first.dispose();
    await expectLater(challenge(1), throwsA(isA<PlatformException>()));
  });

  test('a licence callback that throws tells native why', () async {
    WebosVideoPlayer.configureSource(
      _url,
      drm((c) async => throw StateError('HTTP 403')),
    );
    await start();
    await expectLater(
      challenge(1),
      throwsA(
        isA<PlatformException>().having(
          (e) => e.message,
          'message',
          contains('HTTP 403'),
        ),
      ),
    );
  });

  test(
    'a size from the track list is what the app gets; it places nothing',
    () async {
      final c = await start(
        initialized: {'width': 1280, 'height': 544, 'sizeFromTracks': true},
      );
      expect(c.value.size, const Size(1280, 544));
      expect(WebosVideoPlayerPlatform.current!.sourceSize(1), Size.zero);
      native.eventsById[1]!.add({
        'event': 'videoSize',
        'width': 640,
        'height': 272,
      });
      await settle();
      expect(
        WebosVideoPlayerPlatform.current!.sourceSize(1),
        const Size(640, 272),
      );
    },
  );

  group('audio tracks', () {
    Future<List<bool>> selected(VideoPlayerController c) async => [
      for (final t in await c.getAudioTracks()) t.isSelected,
    ];
    const tracks = {
      'audioTracks': [
        {'language': 'en', 'trackId': 0},
        {'language': 'ar', 'trackId': 1},
      ],
    };

    test('the choice the platform accepted is selected', () async {
      final c = await start(initialized: tracks);
      expect(await selected(c), [false, false]);
      await c.selectAudioTrack('1');
      expect(await selected(c), [false, true]);
      native.selectError = PlatformException(code: 'select_failed');
      await expectLater(
        c.selectAudioTrack('0'),
        throwsA(isA<PlatformException>()),
      );
      expect(await selected(c), [false, true]);
    });

    test('one a new pipeline refuses is selected no more', () async {
      final c = await start(initialized: tracks);
      await c.selectAudioTrack('1');
      native.lifecycle.add('hidden');
      await settle();
      expect(await selected(c), [false, true]);
      native.selectError = PlatformException(code: 'select_failed');
      native.lifecycle.add('resumed');
      await settle();
      native.eventsById[1]!.add({'event': 'onLoaded'});
      await settle();
      expect(await selected(c), [false, false]);
    });
  });

  test('back from Home without a window: the app sees an error', () async {
    final c = await start();
    native.lifecycle.add('hidden');
    await settle();
    windows.createError = PlatformException(code: 'x');
    native.lifecycle.add('resumed');
    await settle();
    expect(c.value.hasError, isTrue);
    await c.dispose();
    expect(log.where((l) => l.startsWith('window.dispose')), hasLength(1));
  });

  test('a player that cannot be created leaves no window behind', () async {
    native.createError = PlatformException(code: 'x', message: 'no player');
    final c = VideoPlayerController.networkUrl(Uri.parse(_url));
    await expectLater(c.initialize(), throwsA(isA<PlatformException>()));
    expect(log, contains('window.dispose:w1'));
  });

  group('WebosVideoPlayer', () {
    final Map<String, Object? Function(VideoPlayerController)> getters = {
      'subtitleTracks': WebosVideoPlayer.subtitleTracks,
      'isLive': WebosVideoPlayer.isLive,
      'duration': WebosVideoPlayer.duration,
      'isSeekable': WebosVideoPlayer.isSeekable,
      'currentRendition': WebosVideoPlayer.currentRendition,
    };
    final Map<String, Future<void> Function(VideoPlayerController)> actions = {
      'selectSubtitleTrack': (c) => WebosVideoPlayer.selectSubtitleTrack(c, 0),
      'selectExternalSubtitle': WebosVideoPlayer.selectExternalSubtitle,
      'setSubtitleEnabled': (c) => WebosVideoPlayer.setSubtitleEnabled(c, true),
      'setSubtitleSync': (c) =>
          WebosVideoPlayer.setSubtitleSync(c, Duration.zero),
      'setSubtitleStyle': (c) => WebosVideoPlayer.setSubtitleStyle(
        c,
        const WebosSubtitleStyle(fontSize: 1),
      ),
      'setSubtitleSource': (c) =>
          WebosVideoPlayer.setSubtitleSource(c, Uri.parse('https://a/en.smi')),
      'seekToLiveEdge': WebosVideoPlayer.seekToLiveEdge,
    };

    Future<void> allFail(VideoPlayerController c, {String? because}) async {
      final Matcher error = throwsA(
        isA<StateError>().having(
          (e) => e.message,
          'message',
          contains(because ?? 'not initialized, or already disposed'),
        ),
      );
      if (because == null) {
        for (final MapEntry(:key, :value) in getters.entries) {
          expect(() => value(c), error, reason: key);
        }
      }
      for (final MapEntry(:key, :value) in actions.entries) {
        await expectLater(value(c), error, reason: key);
      }
    }

    test('before initialize() and after dispose(): a StateError', () async {
      final c = VideoPlayerController.networkUrl(Uri.parse(_url));
      await allFail(c);
      final Future<void> done = c.initialize();
      while (native.eventsById[1]?.hasListener != true) {
        await settle();
      }
      await allFail(c); // Created, but nothing is known yet.
      native.eventsById[1]!.add({'event': 'initialized', 'duration': 1});
      await done;
      await c.dispose();
      log.clear();
      await allFail(c);
      expect(log, isEmpty);
    });

    test('a failed player: only the getters answer', () async {
      final c = await start();
      native.failNatively(1, '100', '100 x');
      await settle();
      expect(c.value.hasError, isTrue);
      expect(WebosVideoPlayer.duration(c), const Duration(minutes: 1));
      await allFail(c, because: 'failed');
    });

    test('they reach the player of the controller', () async {
      await start(url: 'https://a/other');
      final c = await start(
        initialized: {
          'live': true,
          'seekable': true,
          'subtitleTracks': [
            {'language': 'en', 'trackId': 0},
          ],
        },
      );
      log.clear();
      for (final act in actions.values) {
        await act(c);
      }
      expect(log, [
        'track:2:text:0',
        'track:2:externalText:0',
        'subs:2:true',
        'sync:2:0',
        'size=1:2',
        'source=https://a/en.smi(null):2',
        'unload:2',
        'unloaded:2',
        'window.dispose:w2',
        'reload:2:w3',
      ]);
      expect(WebosVideoPlayer.isLive(c), isTrue);
      expect(WebosVideoPlayer.isSeekable(c), isTrue);
      expect(WebosVideoPlayer.duration(c), isNull);
      expect(WebosVideoPlayer.subtitleTracks(c).single.language, 'en');
      native.eventsById[2]!.add({'event': 'videoInfo', 'height': 720});
      await settle();
      expect(WebosVideoPlayer.currentRendition(c)!.height, 720);
    });

    test('on another platform', () async {
      final c = await start();
      WebosVideoPlayerPlatform.current = null;
      expect(WebosVideoPlayer.isActive, isFalse);
      WebosVideoPlayer.configureSource(_url, const WebosSourceOptions());
      WebosVideoPlayer.lunaCall = null;
      expect(
        [for (final get in getters.values) get(c)],
        [isEmpty, isFalse, isNull, isNull, isNull],
      );
      for (final MapEntry(:key, :value) in actions.entries) {
        await expectLater(value(c), throwsUnsupportedError, reason: key);
      }
    });
  });
}
