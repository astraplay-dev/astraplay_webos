import 'dart:typed_data';
import 'dart:ui';

import 'package:astraplay_webos/src/drm.dart';
import 'package:astraplay_webos/src/source_options.dart';
import 'package:astraplay_webos/src/tracks.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  test('WebosDrmConfig maps to the native contract', () {
    final c = WebosDrmConfig(
      scheme: WebosDrmScheme.widevine,
      licenseCallback: (Uint8List ch) async => ch,
    );
    expect(c.toNativeMap(), {
      'drmType': 2,
      'licenseServerUrl': null,
      'useLicenseCallback': true,
    });
    expect(
      const WebosDrmConfig(
        scheme: WebosDrmScheme.playReady,
        licenseServerUrl: 'https://l',
      ).toNativeMap(),
      {
        'drmType': 1,
        'licenseServerUrl': 'https://l',
        'useLicenseCallback': false,
      },
    );
  });

  test('registry hands options out once per URL', () {
    final r = SourceRegistry();
    const o = WebosSourceOptions(
      drm: WebosDrmConfig(scheme: WebosDrmScheme.widevine),
    );
    r.set('https://a/m.mpd', o);
    expect(r.take('https://a/m.mpd'), same(o));
    expect(r.take('https://a/m.mpd'), isNull);
    expect(r.take('https://other'), isNull);
  });

  test('a maximum size that is not a real size is refused', () {
    final r = SourceRegistry();
    for (final bad in const [Size.zero, Size(1280, -1), Size.infinite]) {
      expect(
        () => r.set('https://a', WebosSourceOptions(maxVideoSize: bad)),
        throwsArgumentError,
      );
    }
    r.set('https://a', const WebosSourceOptions(maxVideoSize: Size(1280, 720)));
    expect(r.take('https://a')!.maxVideoSize, const Size(1280, 720));
  });

  test(
    'WebosMediaTrack.listFrom reads native track maps and tolerates null',
    () {
      final t = WebosMediaTrack.listFrom([
        {'language': 'en', 'trackId': 'a1'},
        {'language': 'ar', 'trackId': 'a2'},
      ]);
      expect(t.map((e) => '${e.index}:${e.language}:${e.trackId}'), [
        '0:en:a1',
        '1:ar:a2',
      ]);
      expect(WebosMediaTrack.listFrom(null), isEmpty);
      expect(WebosMediaTrack.listFrom([{}]).single.language, '');
    },
  );

  test('a negative start position is refused', () {
    expect(
      () => SourceRegistry().set(
        'u',
        const WebosSourceOptions(startPosition: Duration(milliseconds: -1)),
      ),
      throwsArgumentError,
    );
    SourceRegistry().set(
      'u',
      const WebosSourceOptions(startPosition: Duration.zero),
    );
  });

  test(
    'a retry policy without attempts or with a negative wait is refused',
    () {
      for (final policy in const [
        WebosRetryPolicy(maxAttempts: 0),
        WebosRetryPolicy(maxAttempts: 1, delay: Duration(seconds: -1)),
      ]) {
        expect(
          () => SourceRegistry().set('u', WebosSourceOptions(retry: policy)),
          throwsArgumentError,
        );
      }
    },
  );

  test('the wait doubles up to a minute', () {
    const policy = WebosRetryPolicy(maxAttempts: 99);
    expect(
      [
        for (final n in [1, 2, 3, 5, 6, 80]) policy.delayFor(n).inSeconds,
      ],
      [2, 4, 8, 32, 60, 60],
    );
    const slow = WebosRetryPolicy(maxAttempts: 2, delay: Duration(minutes: 5));
    expect(slow.delayFor(2), const Duration(minutes: 5));
    const none = WebosRetryPolicy(maxAttempts: 2, delay: Duration.zero);
    expect(none.delayFor(2), Duration.zero);
  });
}
