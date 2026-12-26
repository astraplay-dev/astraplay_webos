import 'package:flutter/foundation.dart' show internal;

/// One audio or subtitle track reported by the platform.
class WebosMediaTrack {
  /// Creates a track.
  const WebosMediaTrack({
    required this.index,
    required this.language,
    required this.trackId,
  });

  /// Position in the platform's list; pass it to the select methods.
  final int index;

  /// Language code as the stream reports it, or empty.
  final String language;

  /// The stream's own track id, or empty.
  final String trackId;

  /// Reads the track list the native player sends.
  @internal
  static List<WebosMediaTrack> listFrom(Object? raw) {
    if (raw is! List) return const <WebosMediaTrack>[];
    return <WebosMediaTrack>[
      for (var i = 0; i < raw.length; i++)
        WebosMediaTrack(
          index: i,
          language: (raw[i] as Map)['language']?.toString() ?? '',
          trackId: (raw[i] as Map)['trackId']?.toString() ?? '',
        ),
    ];
  }

  @override
  String toString() => 'WebosMediaTrack($index, $language, $trackId)';
}

/// One video quality of a stream. A field the platform did not report is null.
class WebosVideoRendition {
  /// Creates a rendition.
  const WebosVideoRendition({
    this.width,
    this.height,
    this.bitrate,
    this.frameRate,
    this.codec,
  });

  /// Width in pixels.
  final int? width;

  /// Height in pixels.
  final int? height;

  /// Bitrate as the platform reports it. LG's guide gives no unit.
  final int? bitrate;

  /// Frames per second.
  final double? frameRate;

  /// Codec name as the platform reports it.
  final String? codec;

  /// Reads one rendition the native player sends. Values that cannot be real
  /// (zero, negative, empty) count as not reported.
  @internal
  static WebosVideoRendition from(Object? raw) {
    final Map<Object?, Object?> map = raw is Map ? raw : const {};
    num? positive(String key) {
      final Object? value = map[key];
      return value is num && value > 0 ? value : null;
    }

    final Object? codec = map['codec'];
    return WebosVideoRendition(
      width: positive('width')?.toInt(),
      height: positive('height')?.toInt(),
      bitrate: positive('bitrate')?.toInt(),
      frameRate: positive('frameRate')?.toDouble(),
      codec: codec is String && codec.isNotEmpty ? codec : null,
    );
  }

  /// Reads the video track list the native player sends.
  @internal
  static List<WebosVideoRendition> listFrom(Object? raw) =>
      <WebosVideoRendition>[
        if (raw is List)
          for (final Object? entry in raw) from(entry),
      ];

  @override
  String toString() =>
      'WebosVideoRendition(${width}x$height, $bitrate, $frameRate, $codec)';
}
