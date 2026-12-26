import 'dart:async';

import 'package:astraplay_webos/src/drm.dart';
import 'package:astraplay_webos/src/messages.g.dart';
import 'package:astraplay_webos/src/native_api.dart';
import 'package:astraplay_webos/src/platform.dart';
import 'package:astraplay_webos/src/source_options.dart';
import 'package:fake_async/fake_async.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player/video_player.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'fakes.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();
  late List<String> log;
  late FakeNative native;
  late FakeWindows windows;
  late WebosVideoPlayerPlatform p;

  setUp(() async {
    log = [];
    native = FakeNative(log);
    windows = FakeWindows(log);
    p = WebosVideoPlayerPlatform.withHost(native, windows);
    await p.init();
  });

  Future<int> create([String uri = 'https://a/v.m3u8']) async =>
      (await p.createWithOptions(
        VideoCreationOptions(
          dataSource: DataSource(
            sourceType: DataSourceType.network,
            uri: uri,
            formatHint: VideoFormat.hls,
          ),
          viewType: VideoViewType.platformView,
        ),
      ))!;

  Future<void> settle() => Future<void>.delayed(Duration.zero);

  test('registers as the current instance', () {
    expect(WebosVideoPlayerPlatform.current, same(p));
  });

  test('create exports a window and forwards the source', () async {
    final id = await create();
    expect(log, contains('create:$id:w1'));
    expect(native.lastCreate!.uri, 'https://a/v.m3u8');
    expect(native.lastCreate!.formatHint, 'hls');
    expect(native.lastCreate!.drm, isNull);
  });

  test(
    'dispose destroys the window only after native unload completes',
    () async {
      final id = await create();
      native.disposeGate = Completer<void>();
      final done = p.dispose(id);
      await settle();
      expect(log, contains('native.dispose:$id'));
      expect(log, isNot(contains('window.dispose:w1')));
      native.disposeGate!.complete();
      await done;
      expect(
        log.indexOf('native.disposed:$id'),
        lessThan(log.indexOf('window.dispose:w1')),
      );
    },
  );

  test(
    'dispose still releases the window when native dispose throws',
    () async {
      final id = await create();
      native.disposeGate = Completer<void>()
        ..completeError(PlatformException(code: 'x'));
      await expectLater(p.dispose(id), throwsA(isA<PlatformException>()));
      expect(log, contains('window.dispose:w1'));
    },
  );

  test(
    'configured DRM reaches native and the licence callback answers',
    () async {
      p.sources.set(
        'https://a/drm.mpd',
        WebosSourceOptions(
          drm: WebosDrmConfig(
            scheme: WebosDrmScheme.widevine,
            licenseCallback: (c) async => Uint8List.fromList([...c, 9]),
          ),
        ),
      );
      await create('https://a/drm.mpd');
      expect(native.lastCreate!.drm, {
        'drmType': 2,
        'licenseServerUrl': null,
        'useLicenseCallback': true,
      });

      const codec = StandardMethodCodec();
      final completer = Completer<ByteData?>();
      TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger
          .handlePlatformMessage(
            'dev.flutter.video_player_drm.drm',
            codec.encodeMethodCall(
              MethodCall('requestDrmLicense', {
                'challenge': Uint8List.fromList([1, 2]),
                'sessionId': 's',
                'textureId': 1,
              }),
            ),
            completer.complete,
          );
      expect(
        codec.decodeEnvelope((await completer.future)!),
        Uint8List.fromList([1, 2, 9]),
      );
    },
  );

  test(
    'initialized event records size and tracks; stock audio-track API works',
    () async {
      final id = await create();
      final events = <VideoEvent>[];
      p.videoEventsFor(id).listen(events.add);
      native.eventsById[id]!.add({
        'event': 'initialized',
        'duration': 1000,
        'width': 1920,
        'height': 1080,
        'audioTracks': [
          {'language': 'en', 'trackId': 'a'},
          {'language': 'ar', 'trackId': 'b'},
        ],
        'subtitleTracks': [
          {'language': 'en', 'trackId': 's'},
        ],
      });
      await settle();
      expect(events.single.eventType, VideoEventType.initialized);
      native.eventsById[id]!.add({'event': 'onLoaded'});
      await settle();
      expect(p.sourceSize(id).width, 1920);
      expect(p.subtitleTracks(id).single.language, 'en');

      expect(p.isAudioTrackSupportAvailable(), isTrue);
      var tracks = await p.getAudioTracks(id);
      expect(tracks.map((t) => '${t.id}:${t.language}:${t.isSelected}'), [
        '0:en:false',
        '1:ar:false',
      ]);

      await p.selectAudioTrack(id, '1');
      expect(log, contains('track:$id:audio:1'));
      tracks = await p.getAudioTracks(id);
      expect(tracks.map((t) => t.isSelected), [false, true]);

      expect(() => p.selectAudioTrack(id, 'x'), throwsArgumentError);
      expect(() => p.selectAudioTrack(id, '5'), throwsArgumentError);
    },
  );

  test('selectAudioTrack reports a bad id as a failed Future', () async {
    final id = await create();
    await expectLater(p.selectAudioTrack(id, 'x'), throwsArgumentError);
    await expectLater(p.selectAudioTrack(id, '0'), throwsArgumentError);
  });

  test(
    'a resume that gets no window stores none, and dispose skips it',
    () async {
      final id = await create();
      p.videoEventsFor(id).listen((_) {}, onError: (_) {});
      native.lifecycle.add('hidden');
      await settle();
      windows.createReturnsNull = true;
      native.lifecycle.add('resumed');
      await settle();
      await settle();
      expect(log, contains('reload:$id:invalid'));
      expect(p.hasWindow(id), isFalse);
      await p.dispose(id);
      expect(log, isNot(contains('window.dispose:invalid')));
    },
  );

  test('subtitle controls reach native', () async {
    final id = await create();
    p.videoEventsFor(id).listen((_) {});
    native.eventsById[id]!.add({'event': 'onLoaded'});
    await settle();
    await p.selectSubtitleTrack(id, 0);
    await p.setSubtitleEnabled(id, true);
    await p.setSubtitleSync(id, const Duration(milliseconds: 250));
    expect(
      log,
      containsAll(['track:$id:text:0', 'subs:$id:true', 'sync:$id:250']),
    );
  });

  test('volume 1.0 is accepted, 0.0 without a bridge is unsupported', () async {
    final id = await create();
    await p.setVolume(id, 1.0);
    expect(
      () => p.setVolume(id, 0.0),
      throwsA(
        isA<PlatformException>().having((e) => e.code, 'code', 'unsupported'),
      ),
    );
  });

  test(
    'hidden waits for unload before destroying the window; resumed reloads',
    () async {
      final id = await create();
      p.videoEventsFor(id).listen((_) {});
      native.lifecycle.add('hidden');
      await settle();
      await settle();
      expect(
        log,
        containsAllInOrder(['unload:$id', 'unloaded:$id', 'window.dispose:w1']),
      );
      native.lifecycle.add('resumed');
      await settle();
      await settle();
      expect(log, contains('reload:$id:w2'));
    },
  );

  test('hidden still releases the window when unload never reports back', () {
    fakeAsync((async) {
      final fl = <String>[];
      final n = FakeNative(fl)..unloadReplies = false;
      final q = WebosVideoPlayerPlatform.withHost(n, FakeWindows(fl));
      q.init();
      async.flushMicrotasks();
      q.createWithOptions(
        VideoCreationOptions(
          dataSource: DataSource(
            sourceType: DataSourceType.network,
            uri: 'https://a',
          ),
          viewType: VideoViewType.platformView,
        ),
      );
      async.flushMicrotasks();
      n.lifecycle.add('hidden');
      // Native replies by itself, later when it unloads several players: each
      // call to the platform may take its time, and every wait is 3 s after it.
      async.elapse(const Duration(seconds: 29));
      expect(fl, isNot(contains('window.dispose:w1')));
      async.elapse(const Duration(seconds: 2));
      expect(fl, contains('window.dispose:w1'));
    });
  });

  test(
    'resumed right after hidden reloads only once the unload is done',
    () async {
      final id = await create();
      p.videoEventsFor(id).listen((_) {});
      native.unloadGate = Completer<void>();
      native.lifecycle.add('hidden');
      await settle();
      native.lifecycle.add('resumed');
      await settle();
      expect(log, isNot(contains('reload:$id:w2')));
      native.unloadGate!.complete();
      await settle();
      expect(
        log,
        containsAllInOrder([
          'unload:$id',
          'window.dispose:w1',
          'reload:$id:w2',
        ]),
      );
      expect(p.hasWindow(id), isTrue);
    },
  );

  test(
    'hidden during the resume loop leaves nothing loaded while hidden',
    () async {
      final id = await create();
      p.videoEventsFor(id).listen((_) {});
      native.lifecycle.add('hidden');
      await settle();
      windows.createGate = Completer<void>();
      native.lifecycle.add('resumed');
      await settle();
      native.lifecycle.add('hidden');
      await settle();
      windows.createGate!.complete();
      await settle();
      expect(p.hasWindow(id), isFalse);
      expect(
        log.lastIndexOf('unload:$id'),
        greaterThan(log.indexOf('reload:$id:w2')),
      );
      expect(log, contains('window.dispose:w2'));
    },
  );

  test(
    'dispose during the resume loop destroys the window made for it',
    () async {
      final id = await create();
      p.videoEventsFor(id).listen((_) {});
      native.lifecycle.add('hidden');
      await settle();
      windows.createGate = Completer<void>();
      native.lifecycle.add('resumed');
      await settle();
      await p.dispose(id);
      windows.createGate!.complete();
      await settle();
      expect(log, contains('window.dispose:w2'));
      expect(log, isNot(contains('reload:$id:w2')));
    },
  );

  test('a failing unload while hidden still destroys the window', () async {
    final id = await create();
    native.unloadError = PlatformException(code: 'x');
    native.lifecycle.add('hidden');
    await settle();
    expect(log, contains('window.dispose:w1'));
    expect(p.hasWindow(id), isFalse);
  });

  test('one failed window on resume does not stop the other players', () async {
    final a = await create();
    final b = await create('https://a/b.m3u8');
    p.videoEventsFor(a).listen((_) {}, onError: (_) {});
    p.videoEventsFor(b).listen((_) {});
    native.lifecycle.add('hidden');
    await settle();
    windows.createError = PlatformException(code: 'x');
    native.lifecycle.add('resumed');
    await settle();
    // Native reports an error for this one.
    expect(log, contains('reload:$a:invalid'));
    expect(log, contains('reload:$b:w3'));
  });

  test(
    'a pipeline error is contained when the window cannot be destroyed',
    () async {
      final id = await create();
      p.videoEventsFor(id).listen((_) {});
      windows.disposeError = PlatformException(code: 'x');
      native.eventsById[id]!.add({'event': 'onError'});
      await settle();
      expect(p.hasWindow(id), isFalse);
    },
  );

  test(
    'a native error fails initialize(), sets hasError and frees the window',
    () async {
      VideoPlayerPlatform.instance = p;
      final c = VideoPlayerController.networkUrl(Uri.parse('https://a/bad'));
      final init = c.initialize();
      while (native.eventsById[1]?.hasListener != true) {
        await settle();
      }
      native.failNatively(1, '-1', '-1 bad uri');
      await expectLater(
        init,
        throwsA(
          isA<PlatformException>().having(
            (e) => e.message,
            'message',
            '-1 bad uri',
          ),
        ),
      );
      expect(c.value.hasError, isTrue);
      expect(c.value.errorDescription, '-1 bad uri');
      await settle();
      expect(log, contains('window.dispose:w1'));

      await c.dispose();
      expect(log, contains('native.dispose:1:unknown'));
      expect(log.where((l) => l.startsWith('window.dispose')).length, 1);
    },
  );

  test('a pipeline error releases the window after the unload', () async {
    final id = await create();
    p.videoEventsFor(id).listen((_) {}, onError: (_) {});
    native.unloadGate = Completer<void>();
    native.failNatively(id, '100', '100 x');
    await settle();
    expect(log, contains('unload:$id'));
    expect(log, isNot(contains('window.dispose:w1')));
    native.unloadGate!.complete();
    await settle();
    expect(log, containsAllInOrder(['unloaded:$id', 'window.dispose:w1']));
  });

  test('disposing a failed player does not destroy the window early', () async {
    final id = await create();
    final sub = p.videoEventsFor(id).listen((_) {}, onError: (_) {});
    native.unloadGate = Completer<void>();
    // As VideoPlayerController.dispose(): the error event is never seen.
    await sub.cancel();
    native.failNatively(id, '100', '100 x');
    final done = p.dispose(id);
    await settle();
    expect(log, isNot(contains('window.dispose:w1')));
    native.unloadGate!.complete();
    await done;
    expect(log.where((l) => l == 'window.dispose:w1'), hasLength(1));
  });

  test('onUnloaded alone does not destroy the window of a hide', () async {
    final id = await create();
    p.videoEventsFor(id).listen((_) {});
    native.unloadGate = Completer<void>();
    native.lifecycle.add('hidden');
    await settle();
    // Another one, of the pipeline the system took just before the hide.
    native.eventsById[id]!.add({'event': 'onUnloaded'});
    await settle();
    expect(log, isNot(contains('window.dispose:w1')));
    native.unloadGate!.complete();
    await settle();
    expect(log.last, 'window.dispose:w1');
  });

  test('two players hidden together: each window waits for its own', () async {
    final a = await create();
    await create('https://a/b.m3u8');
    p.videoEventsFor(a).listen((_) {});
    native.disposeGate = Completer<void>();
    final done = p.dispose(a);
    native.lifecycle.add('hidden');
    await settle();
    expect(log, contains('window.dispose:w2'));
    expect(log, isNot(contains('window.dispose:w1')));
    native.disposeGate!.complete();
    await done;
    expect(log.last, 'window.dispose:w1');
  });

  test('a failure in the log shows only the host of the source', () async {
    final lines = <String?>[];
    final original = debugPrint;
    debugPrint = (String? message, {int? wrapWidth}) => lines.add(message);
    addTearDown(() => debugPrint = original);
    const url = 'https://h.x/a b?token=SECRET';
    await create(url);
    native.unloadError = PlatformException(code: 'x', message: 'busy: $url');
    native.lifecycle.add('hidden');
    await settle();
    expect(lines.single, contains('busy: https://h.x/...'));
    expect(lines.single, isNot(contains('SECRET')));
  });

  test('the start position reaches native, for one player only', () async {
    p.sources.set(
      'https://a/v.m3u8',
      const WebosSourceOptions(startPosition: Duration(minutes: 1)),
    );
    await create();
    expect(native.lastCreate!.startPosition, const Duration(minutes: 1));
    await create();
    expect(native.lastCreate!.startPosition, isNull);
  });

  test('the start position is sent to the native plugin in ms', () async {
    const String channel =
        'dev.flutter.pigeon.astraplay_webos.WebOsVideoPlayerApi.create';
    Object? sent;
    final messenger =
        TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger;
    messenger.setMockMessageHandler(channel, (ByteData? data) async {
      sent = WebOsVideoPlayerApi.pigeonChannelCodec.decodeMessage(data);
      return WebOsVideoPlayerApi.pigeonChannelCodec.encodeMessage(<Object?>[
        TextureMessage(textureId: 1),
      ]);
    });
    addTearDown(() => messenger.setMockMessageHandler(channel, null));
    await PigeonNativeApi().create(
      const CreateRequest(
        windowId: 'w',
        uri: 'u',
        startPosition: Duration(seconds: 90),
      ),
    );
    final message = (sent! as List<Object?>).single! as CreateMessage;
    expect(message.startPosition, 90000);
  });
}
