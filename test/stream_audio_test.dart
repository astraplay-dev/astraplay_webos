import 'dart:async';

import 'package:astraplay_webos/src/stream_audio.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

Matcher _code(String code) =>
    throwsA(isA<PlatformException>().having((e) => e.code, 'code', code));

void main() {
  late List<Map<String, dynamic>> calls;
  late StreamAudio audio;
  Map<String, dynamic>? reply;

  setUp(() {
    calls = [];
    reply = {'returnValue': true};
    audio = StreamAudio(
      () => (uri, payload) async {
        calls.add({'uri': uri, ...payload});
        return reply;
      },
    );
  });

  test('default volume 1.0 succeeds without any Luna call', () async {
    await StreamAudio(() => null).setVolume(1, 1.0);
    await audio.setVolume(1, 1.0);
    expect(calls, isEmpty);
  });

  test(
    'mute requested before the pipeline id is applied when it arrives',
    () async {
      await audio.setVolume(1, 0.0);
      expect(calls, isEmpty);
      audio.onMediaId(1, '_a');
      await Future<void>.delayed(Duration.zero);
      expect(calls.single, {
        'uri': StreamAudio.muteUri,
        'mediaId': '_a',
        'isMuteOn': true,
      });
    },
  );

  test('a reload gets the mute re-applied; unmute is sent once', () async {
    audio.onMediaId(1, '_a');
    await audio.setVolume(1, 0.0);
    audio.onMediaId(1, '_b');
    await Future<void>.delayed(Duration.zero);
    await audio.setVolume(1, 1.0);
    await audio.setVolume(1, 1.0);
    expect(calls.map((c) => '${c['mediaId']}:${c['isMuteOn']}'), [
      '_a:true',
      '_b:true',
      '_b:false',
    ]);
  });

  test('a quick mute then unmute ends audible', () async {
    final sent = <bool>[];
    final replies = <Completer<Map<String, dynamic>?>>[];
    final a = StreamAudio(
      () => (uri, payload) {
        sent.add(payload['isMuteOn'] as bool);
        final reply = Completer<Map<String, dynamic>?>();
        replies.add(reply);
        return reply.future;
      },
    );
    a.onMediaId(1, '_a');
    final mute = a.setVolume(1, 0.0);
    await Future<void>.delayed(Duration.zero);
    final unmute = a.setVolume(1, 1.0);
    await Future<void>.delayed(Duration.zero);
    replies.first.complete({'returnValue': true});
    await Future<void>.delayed(Duration.zero);
    expect(sent, [true, false]);
    replies.last.complete({'returnValue': true});
    await mute;
    await unmute;
    expect(sent, [true, false]);
  });

  test('forget drops state so a new player starts audible', () async {
    audio.onMediaId(1, '_a');
    await audio.setVolume(1, 0.0);
    audio.forget(1);
    audio.onMediaId(1, '_c');
    await Future<void>.delayed(Duration.zero);
    expect(calls.length, 1);
  });

  test('invalid, partial, refused and bridgeless requests throw', () async {
    expect(() => audio.setVolume(1, -1), _code('invalid'));
    expect(() => audio.setVolume(1, 0.5), _code('unsupported'));
    audio.onMediaId(1, '_a');
    reply = {'returnValue': false, 'errorText': 'no'};
    expect(() => audio.setVolume(1, 0.0), _code('mute_failed'));
    final bare = StreamAudio(() => null)..onMediaId(2, '_z');
    expect(() => bare.setVolume(2, 0.0), _code('unsupported'));
  });
}
