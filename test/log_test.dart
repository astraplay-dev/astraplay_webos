import 'package:astraplay_webos/src/log.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  test('a logged message shows only the host of a URL', () {
    final lines = <String?>[];
    final original = debugPrint;
    debugPrint = (String? message, {int? wrapWidth}) => lines.add(message);
    addTearDown(() => debugPrint = original);

    logMessage('no https://u:p@a.example:8443/t0k3n/s.vtt?k=1 for (7): x');
    logMessage(r'"uri":"https:\/\/a.example\/t0k3n" and http://b.example');
    logMessage('file:///media/a.vtt is missing');

    expect(lines, [
      'no https://a.example:8443/... for (7): x',
      '"uri":"https://a.example/..." and http://b.example',
      'file:///media/a.vtt is missing',
    ]);
  });

  // The reviewer's leaks, and what must be left of them.
  const Map<String, String> held = {
    "https://h.x/o'brien/SECRET?t=1": 'https://h.x/...',
    'https://h.x/a b?token=SECRET': 'https://h.x/...',
    "https://us'er:SECRET@h.x/a": 'https://h.x/...',
    'cdn.x/a?token=SECRET': 'cdn.x/...',
    '//cdn.x:81/SECRET': '//cdn.x:81/...',
    'profile://h/SECRET': 'profile://h/...',
    'https://u:SEC RET/x@h.x/a': '(unreadable URL)',
    'https://[::1]:80/SECRET': 'https://[::1]:80/...',
    'https://h.x': 'https://h.x',
    'file:///media/a b.mp4': 'file:///media/a b.mp4',
  };
  held.forEach((String url, String shown) {
    test('a URL the code holds is logged as $shown: $url', () {
      final lines = <String?>[];
      final original = debugPrint;
      debugPrint = (String? message, {int? wrapWidth}) => lines.add(message);
      addTearDown(() => debugPrint = original);
      expect(urlForLog(url), shown);
      logMessage('cannot open "$url", 2 times: $url', urls: [url]);
      expect(lines, ['cannot open "$shown", 2 times: $shown']);
    });
  });

  test('an apostrophe does not end a URL in a text', () {
    final lines = <String?>[];
    final original = debugPrint;
    debugPrint = (String? message, {int? wrapWidth}) => lines.add(message);
    addTearDown(() => debugPrint = original);
    logMessage("no https://h.x/o'brien/SECRET or profile://h/SECRET");
    expect(lines, ['no https://h.x/... or profile://h/...']);
  });
}
