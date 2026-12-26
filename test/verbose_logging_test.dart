import 'dart:async';

import 'package:astraplay_webos/astraplay_webos.dart';
import 'package:astraplay_webos/src/native_api.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'fakes.dart';

void main() {
  const channel = MethodChannel('videoplayer_webos');

  // The first test: once there is a binding it stays.
  test('set before there is a binding, it is sent when the first player '
      'starts', () async {
    final p = WebosVideoPlayerPlatform.withHost(
      PigeonNativeApi(),
      FakeWindows([]),
    );
    WebosVideoPlayer.verboseLogging = true;
    await Future<void>.delayed(Duration.zero);

    final calls = <MethodCall>[];
    TestWidgetsFlutterBinding.ensureInitialized().defaultBinaryMessenger
        .setMockMethodCallHandler(channel, (call) async {
          calls.add(call);
          return null;
        });
    await p.init().catchError((Object _) {}); // Pigeon has no other side here.
    expect(calls.single.method, 'verboseLogging');
    expect(calls.single.arguments, {'enabled': true});
  });

  group('verboseLogging', () {
    late FakeNative native;
    late WebosVideoPlayerPlatform p;

    setUp(() {
      native = FakeNative([]);
      p = WebosVideoPlayerPlatform.withHost(native, FakeWindows([]));
    });

    test('is off by default, and native is told so', () async {
      // A hot restart keeps what native was told before.
      expect(WebosVideoPlayer.verboseLogging, isFalse);
      await p.init();
      expect(native.verbose, [false]);
    });

    test('reaches native at once, before the first player', () async {
      WebosVideoPlayer.verboseLogging = true;
      expect(WebosVideoPlayer.verboseLogging, isTrue);
      expect(native.verbose, [true]);
      WebosVideoPlayer.verboseLogging = false;
      expect(native.verbose, [true, false]);
    });

    test('a failure of native does not reach the app', () async {
      native.verboseError = PlatformException(code: 'x');
      WebosVideoPlayer.verboseLogging = true;
      await Future<void>.delayed(Duration.zero);
      await p.init();
      expect(WebosVideoPlayer.verboseLogging, isTrue);
    });

    test('a slow answer does not let create overtake initialize, which '
        'disposes all players', () async {
      final log = <String>[];
      native = FakeNative(log)..verboseGate = Completer<void>();
      p = WebosVideoPlayerPlatform.withHost(native, FakeWindows(log));
      // video_player does not wait for init().
      final init = p.init();
      final create = p.createWithOptions(
        VideoCreationOptions(
          dataSource: DataSource(
            sourceType: DataSourceType.network,
            uri: 'https://a/v.m3u8',
          ),
          viewType: VideoViewType.platformView,
        ),
      );
      await Future<void>.delayed(const Duration(milliseconds: 5));
      expect(native.verbose, [false]);
      expect(
        log
            .where((l) => l == 'init' || l.startsWith('create:'))
            .map((l) => l.split(':').first),
        ['init', 'create'],
      );
      native.verboseGate!.complete();
      await (init, create).wait;
    });

    test('does nothing on another platform', () {
      WebosVideoPlayerPlatform.current = null;
      WebosVideoPlayer.verboseLogging = true;
      expect(WebosVideoPlayer.verboseLogging, isFalse);
      expect(native.verbose, isEmpty);
    });
  });

  group('native log lines', () {
    const codec = StandardMethodCodec();
    late List<String> printed;

    /// What native does: sends [lines]. Completes with Dart's answer.
    Future<ByteData?> send(List<Object?> lines, {String method = 'log'}) {
      final answer = Completer<ByteData?>();
      TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger
          .handlePlatformMessage(
            channel.name,
            codec.encodeMethodCall(MethodCall(method, lines)),
            answer.complete,
          );
      return answer.future;
    }

    setUp(() {
      TestWidgetsFlutterBinding.ensureInitialized().defaultBinaryMessenger
          .setMockMethodCallHandler(channel, (call) async => null);
      channel.setMethodCallHandler(null);
      printed = <String>[];
      final DebugPrintCallback before = debugPrint;
      debugPrint = (String? line, {int? wrapWidth}) => printed.add(line!);
      addTearDown(() => debugPrint = before);
      WebosVideoPlayerPlatform.withHost(PigeonNativeApi(), FakeWindows([]));
    });

    test('are printed with one prefix, before any player exists', () async {
      WebosVideoPlayer.verboseLogging = true;
      final answer = await send(<Object?>[
        'WebOSPlayer:: url: https://h.x/...',
        'b',
      ]);
      expect(printed, [
        '[astraplay_webos] WebOSPlayer:: url: https://h.x/...',
        '[astraplay_webos] b',
      ]);
      // Native sends the next lines only after an answer.
      expect(codec.decodeEnvelope(answer!), isNull);
    });

    test('stay one line each', () async {
      WebosVideoPlayer.verboseLogging = true;
      await send(<Object?>['a\nb\r\nc']);
      expect(printed, [r'[astraplay_webos] a\nb\r\nc']);
    });

    test('are answered only when they are printed', () async {
      WebosVideoPlayer.verboseLogging = true;
      debugPrint = debugPrintThrottled;
      final out = <String>[];
      await runZoned(
        () async {
          // More than debugPrint prints at once: the rest waits for 1 s.
          var answered = false;
          final answer = send(<Object?>[
            for (var i = 0; i < 40; i++) '$i ${'x' * 800}',
          ]).then((_) => answered = true);
          await Future<void>.delayed(const Duration(milliseconds: 100));
          expect(out.length, inExclusiveRange(0, 40));
          expect(answered, isFalse);
          await answer;
          expect(out, hasLength(40));
        },
        zoneSpecification: ZoneSpecification(
          print: (_, _, _, String line) => out.add(line),
        ),
      );
    });

    test('an unknown call is not implemented', () async {
      WebosVideoPlayer.verboseLogging = true;
      expect(await send(<Object?>[], method: 'other'), isNull);
      expect(printed, isEmpty);
    });

    test('are not listened for on another platform', () async {
      WebosVideoPlayerPlatform.current = null;
      WebosVideoPlayer.verboseLogging = true;
      expect(await send(<Object?>['a']), isNull); // Nobody listens.
      expect(printed, isEmpty);
    });
  });
}
