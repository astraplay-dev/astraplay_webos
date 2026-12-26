import 'dart:async';

import 'package:astraplay_webos/astraplay_webos.dart';
import 'package:astraplay_webos/src/messages.g.dart';
import 'package:astraplay_webos/src/native_api.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'fakes.dart';

void main() {
  final messenger =
      TestWidgetsFlutterBinding.ensureInitialized().defaultBinaryMessenger;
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

  Future<void> emit(int id, String event) async {
    native.eventsById[id]!.add({'event': event});
    await settle();
  }

  Future<int> start({bool loaded = true}) async {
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
    if (loaded) await emit(id, 'onLoaded');
    log.clear();
    return id;
  }

  /// Hides and resumes; returns what the new pipeline was sent.
  Future<List<String>> reload(int id) async {
    native.lifecycle.add('hidden');
    await settle();
    native.lifecycle.add('resumed');
    await settle();
    log.clear();
    await emit(id, 'onLoaded');
    return List.of(log);
  }

  const red = WebosSubtitleStyle(color: WebosSubtitleColor.red);
  const white = WebosSubtitleStyle(color: WebosSubtitleColor.white);
  const full = WebosSubtitleStyle(
    color: WebosSubtitleColor.yellow,
    fontSize: 3,
    position: -1,
    encoding: WebosSubtitleEncoding.utf8,
  );
  final Uri file = Uri.parse('https://a/en.smi');

  Matcher refused(String what) => throwsA(
    isA<PlatformException>()
        .having((e) => e.code, 'code', 'subtitle_failed')
        .having((e) => e.message, 'message', what),
  );

  test('every field of the style reaches native', () async {
    final id = await start();
    await p.setSubtitleStyle(id, full);
    expect(log, ['yellow:$id', 'size=3:$id', 'position=-1:$id', 'UTF-8:$id']);
  });

  test('null fields send nothing and keep the earlier values', () async {
    final id = await start();
    await p.setSubtitleStyle(id, const WebosSubtitleStyle());
    expect(log, isEmpty);
    await p.setSubtitleStyle(id, full);
    log.clear();
    await p.setSubtitleStyle(id, red);
    expect(log, ['red:$id']);
    expect(
      await reload(id),
      unorderedEquals([
        'red:$id',
        'size=3:$id',
        'position=-1:$id',
        'UTF-8:$id',
      ]),
    );
  });

  test('levels outside the documented range fail and change nothing', () async {
    final id = await start();
    for (final bad in const [
      WebosSubtitleStyle(color: WebosSubtitleColor.red, fontSize: -1),
      WebosSubtitleStyle(color: WebosSubtitleColor.red, fontSize: 5),
      WebosSubtitleStyle(color: WebosSubtitleColor.red, position: -3),
      WebosSubtitleStyle(color: WebosSubtitleColor.red, position: 6),
    ]) {
      await expectLater(p.setSubtitleStyle(id, bad), throwsRangeError);
    }
    expect(log, isEmpty);
    expect(await reload(id), isEmpty);
    for (final (size, position) in [(0, -2), (4, 5)]) {
      await p.setSubtitleStyle(
        id,
        WebosSubtitleStyle(fontSize: size, position: position),
      );
    }
    expect(log.last, 'position=5:$id');
  });

  test('the source reaches native, with and without encodings', () async {
    final id = await start();
    await p.setSubtitleSource(id, file);
    await p.setSubtitleSource(
      id,
      file,
      preferredEncodings: 'EUC-KR,WINDOWS-1252',
    );
    expect(log, [
      'source=https://a/en.smi(null):$id',
      'source=https://a/en.smi(EUC-KR,WINDOWS-1252):$id',
    ]);
  });

  test('a source without a scheme fails', () async {
    final id = await start();
    await expectLater(
      p.setSubtitleSource(id, Uri.parse('subs/en.smi')),
      throwsArgumentError,
    );
    expect(log, isEmpty);
  });

  test('set before the video has loaded: applied once loaded', () async {
    final id = await start(loaded: false);
    await p.setSubtitleSource(id, file);
    await p.setSubtitleStyle(id, red);
    await p.setSubtitleStyle(id, white);
    expect(log, isEmpty);
    await emit(id, 'onLoaded');
    expect(log, ['source=https://a/en.smi(null):$id', 'white:$id']);
  });

  test('applied again after resume and after the auto reload', () async {
    final id = await start();
    native.eventsById[id]!.add({
      'event': 'initialized',
      'duration': 1000,
      'videoTracks': [
        {'height': 720},
      ],
    });
    await settle();
    await p.setSubtitleSource(id, file);
    await p.setSubtitleStyle(id, red);
    final want = ['source=https://a/en.smi(null):$id', 'red:$id'];
    expect(await reload(id), want);
    await p.selectVideoTrack(id, const VideoTrack(id: '0', isSelected: false));
    await p.selectVideoTrack(id, null);
    log.clear();
    await emit(id, 'onLoaded');
    expect(log, want);
  });

  test('players keep their own style', () async {
    final a = await start();
    final b = await start();
    await p.setSubtitleStyle(a, red);
    await p.setSubtitleStyle(b, white);
    await reload(a);
    await emit(b, 'onLoaded');
    expect(log, ['red:$a', 'white:$b']);
  });

  test('a refusal fails, and the earlier value stays', () async {
    final id = await start();
    await p.setSubtitleStyle(id, white);
    await p.setSubtitleSource(id, file);
    native.refusedSubtitles.addAll(['red', 'source=https://a/x.smi(null)']);
    await expectLater(p.setSubtitleStyle(id, red), refused('red'));
    await expectLater(
      p.setSubtitleSource(id, Uri.parse('https://a/x.smi')),
      refused('source=https://a/x.smi(null)'),
    );
    expect(await reload(id), [
      'source=https://a/en.smi(null):$id',
      'white:$id',
    ]);
  });

  test('a refused first value is forgotten', () async {
    final id = await start();
    native.refusedSubtitles.add('red');
    await expectLater(p.setSubtitleStyle(id, red), refused('red'));
    expect(await reload(id), isEmpty);
  });

  test('one refused field does not stop the others', () async {
    final id = await start();
    native.refusedSubtitles.addAll(['yellow', 'position=-1']);
    await expectLater(p.setSubtitleStyle(id, full), refused('yellow'));
    expect(await reload(id), ['size=3:$id', 'UTF-8:$id']);
  });

  group('a sidecar file', () {
    const source = 'source=https://a/en.smi(null)';
    List<String> inOrder(int id) => [
      '$source:$id',
      'track:$id:externalText:0',
      'subs:$id:true',
    ];

    test('is selected as externalText, only when the app asks', () async {
      final id = await start();
      await p.setSubtitleSource(id, file);
      expect(log, ['$source:$id']);
      await p.selectExternalSubtitle(id);
      await p.selectExternalSubtitle(id, index: 2);
      expect(log.skip(1), [
        'track:$id:externalText:0',
        'track:$id:externalText:2',
      ]);
      await expectLater(
        p.selectExternalSubtitle(id, index: -1),
        throwsRangeError,
      );
    });

    test('is sent before the selection, set in that order', () async {
      final id = await start(loaded: false);
      await p.setSubtitleSource(id, file);
      await p.selectExternalSubtitle(id);
      await p.setSubtitleEnabled(id, true);
      await emit(id, 'onLoaded');
      expect(log, inOrder(id));
      expect(await reload(id), inOrder(id));
    });

    test('is sent before the selection, set in the opposite order', () async {
      final id = await start(loaded: false);
      await p.setSubtitleEnabled(id, true);
      await p.selectExternalSubtitle(id);
      await p.setSubtitleSource(id, file);
      await emit(id, 'onLoaded');
      expect(log, inOrder(id));
      expect(await reload(id), inOrder(id));
    });

    test('changed after the selection comes first on a reload', () async {
      final id = await start();
      await p.setSubtitleSource(id, file);
      await p.selectExternalSubtitle(id);
      await p.setSubtitleSource(id, Uri.parse('https://a/ar.smi'));
      expect(await reload(id), [
        'source=https://a/ar.smi(null):$id',
        'track:$id:externalText:0',
      ]);
    });

    test('and an embedded track: the newest selection wins', () async {
      final id = await start();
      await p.setSubtitleSource(id, file);
      await p.selectSubtitleTrack(id, 1);
      await p.selectExternalSubtitle(id);
      expect(await reload(id), ['$source:$id', 'track:$id:externalText:0']);
      await p.selectSubtitleTrack(id, 1);
      expect(await reload(id), ['$source:$id', 'track:$id:text:1']);
    });

    test('refused falls back to the embedded track chosen before', () async {
      final id = await start();
      await p.selectSubtitleTrack(id, 1);
      native.refusedSubtitles.add('externalText:0');
      await expectLater(
        p.selectExternalSubtitle(id),
        throwsA(isA<PlatformException>()),
      );
      expect(await reload(id), ['track:$id:text:1']);
    });
  });

  test('two refusals in flight fall back to the last accepted value', () async {
    final id = await start();
    await p.setSubtitleStyle(id, white);
    native
      ..refusedSubtitles.addAll(['red', 'blue'])
      ..subtitleGate = Completer<void>();
    final first = expectLater(p.setSubtitleStyle(id, red), refused('red'));
    final second = expectLater(
      p.setSubtitleStyle(
        id,
        const WebosSubtitleStyle(color: WebosSubtitleColor.blue),
      ),
      refused('blue'),
    );
    native.subtitleGate!.complete();
    await Future.wait([first, second]);
    expect(await reload(id), ['white:$id']);
  });

  test('refused while hidden: the accepted value is used instead', () async {
    final id = await start();
    await p.setSubtitleStyle(id, white);
    native.lifecycle.add('hidden');
    await settle();
    native.refusedSubtitles.add('red');
    await p.setSubtitleStyle(id, red);
    native.lifecycle.add('resumed');
    await settle();
    log.clear();
    await emit(id, 'onLoaded');
    expect(log, ['red:$id', 'white:$id']);
  });

  test('a call that loses its pipeline is applied after the reload', () async {
    final id = await start();
    native
      ..subtitleGate = Completer<void>()
      ..refusedSubtitles.add('red');
    final racing = p.setSubtitleStyle(id, red);
    await emit(id, 'onUnloaded');
    native
      ..subtitleGate!.complete()
      ..subtitleGate = null;
    await racing; // Not refused: there was no pipeline.
    native.refusedSubtitles.clear();
    log.clear();
    await emit(id, 'onLoaded');
    expect(log, ['red:$id']);
  });

  test('the pigeon messages carry the documented names', () async {
    final sent = <Object?>[];
    const prefix = 'dev.flutter.pigeon.astraplay_webos.WebOsVideoPlayerApi';
    for (final method in ['setSubtitleStyle', 'setSubtitleSource']) {
      messenger.setMockDecodedMessageHandler<Object?>(
        BasicMessageChannel<Object?>(
          '$prefix.$method',
          WebOsVideoPlayerApi.pigeonChannelCodec,
        ),
        (message) async {
          sent.add((message! as List).single);
          return <Object?>['subtitle_failed', 'no', null];
        },
      );
    }
    final api = PigeonNativeApi();
    await expectLater(api.setSubtitleStyle(4, full), refused('no'));
    await expectLater(api.setSubtitleSource(4, 'u', 'UTF-8'), refused('no'));
    final style = sent[0]! as SubtitleStyleMessage;
    expect(
      [
        style.textureId,
        style.color,
        style.fontSize,
        style.position,
        style.encoding,
      ],
      [4, 'yellow', 3, -1, 'UTF-8'],
    );
    final source = sent[1]! as SubtitleSourceMessage;
    expect(
      [source.textureId, source.url, source.preferredEncodings],
      [4, 'u', 'UTF-8'],
    );
  });

  test('the values are the ones LG documents', () {
    expect(WebosSubtitleColor.values.map((c) => c.name), [
      'yellow',
      'red',
      'white',
      'green',
      'blue',
    ]);
    expect(WebosSubtitleEncoding.values.map((e) => e.value), [
      'EUCKR',
      'ISO6397',
      for (var i = 1; i <= 9; i++) 'ISO8859-$i',
      'ISO8859-11',
      for (var i = 1250; i <= 1256; i++) 'WINDOWS-$i',
      'UTF-8',
      'UTF-16BE',
      'UTF-16LE',
      'UTF-32',
      'UTF-32BE',
      'UTF-32LE',
      'BIG5',
      'GB2312',
      'CP874',
    ]);
  });
}
