import 'package:flutter/foundation.dart';

final RegExp _url = RegExp(
  r'''\b(?!file:)([a-z][a-z0-9+.-]*):(?://|\\/\\/)(?:[^\s"<>/?#\\]*@)?([^\s"<>/?#\\]*)([/?#\\][^\s"<>]*)?''',
  caseSensitive: false,
);

final RegExp _held = RegExp(
  r'^((?:[a-z][a-z0-9+.-]*:)?//)?(?:[^/?#\\]*@)?'
  r'((?:[a-z0-9._-]+|\[[0-9a-f:.]+\])(?::[0-9]+)?)([/?#\\].*)?$',
  caseSensitive: false,
  dotAll: true,
);

/// What the log may show of [url]: its scheme, host and port. A file URL is
/// returned as it is.
String urlForLog(String url) {
  if (url.startsWith('file://')) return url;
  final Match? m = _held.firstMatch(url);
  if (m == null) return '(unreadable URL)';
  return '${m[1] ?? ''}${m[2]}${m[3] == null ? '' : '/...'}';
}

/// Logs [message] with only the scheme, host and port of its URLs: the rest,
/// also the path, can carry a token. A file URL is kept.
///
/// Pass the URLs the message may be about as [urls]. Others are searched for,
/// which misses a part after a space and a URL without a scheme.
void logMessage(String message, {Iterable<String> urls = const <String>[]}) {
  String text = message;
  for (final String url in urls) {
    if (url.isNotEmpty) text = text.replaceAll(url, urlForLog(url));
  }
  debugPrint(
    text.replaceAllMapped(
      _url,
      (Match m) => '${m[1]}://${m[2]}${m[3] == null ? '' : '/...'}',
    ),
  );
}

/// Prints the lines of the native log that native sends while
/// `WebosVideoPlayer.verboseLogging` is on. Their URLs are cut already.
///
/// Completes when they are out, not only waiting in [debugPrint], which prints
/// about 12 kB per second. Native sends no more until then.
Future<void> printNativeLines(List<Object?> lines) {
  for (final Object? line in lines) {
    final String text = '$line'.replaceAll('\r', r'\r').replaceAll('\n', r'\n');
    debugPrint('[astraplay_webos] $text');
  }
  return debugPrintDone;
}
