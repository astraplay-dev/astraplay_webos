import 'dart:ui' show Size;

import 'package:flutter/foundation.dart' show internal;

import 'drm.dart';

/// webOS-only options for one media URL.
///
/// They are used once, by the first controller with this URL that is
/// initialized after `WebosVideoPlayer.configureSource`. A second call for the
/// same URL replaces the first, so put everything into one.
class WebosSourceOptions {
  /// Creates source options.
  const WebosSourceOptions({
    this.drm,
    this.maxVideoSize,
    this.startPosition,
    this.retry,
    this.lowDelayMode = false,
  });

  /// DRM settings, or null for clear content.
  final WebosDrmConfig? drm;

  /// The largest video size adaptive streaming may pick, or null for the
  /// platform's own limit. LG documents that default as 1920 x 1080.
  ///
  /// Sent as `option.adaptiveStreaming.maxWidth` and `maxHeight`. LG describes
  /// them for the web `mediaOption`, which its native guide says the load
  /// option is the same as.
  final Size? maxVideoSize;

  /// Where the first load starts, or null for the beginning. Returning to the
  /// app, and every other reload, goes on at the current position. Do not set it
  /// for a live stream.
  ///
  /// Sent as `option.transmission.playTime.start`, in milliseconds. LG
  /// describes it for the web `mediaOption`, which its native guide says the
  /// load option is the same as.
  final Duration? startPosition;

  /// How often to load again after a network error, or null to report every
  /// error at once.
  final WebosRetryPolicy? retry;

  /// Whether to ask the platform for less delay on a live stream.
  ///
  /// Sent as `option.lowDelayMode`, which LG's own plugin knows but no LG
  /// guide describes: LG does not document what it does, for which streams, or
  /// what it costs.
  ///
  /// It has no effect if the app passes its own load option in the `payload`
  /// HTTP header: that one is then sent instead.
  final bool lowDelayMode;
}

/// When to load a stream again after a network error.
///
/// Only errors that LG's player reports as a network error (300) or as an HLS
/// server error (HTTP 302, 404, 503 or 504; codes 400 to 403) are retried. A
/// DRM, codec or media-not-found error is reported at once, and so is every
/// other one.
///
/// The controller sees buffering while attempts go on, and the error when they
/// run out. Playback goes on at the last position (a live stream: where the TV
/// starts it) with everything the app set.
/// Leaving the app or disposing the player ends the attempts; returning to the
/// app loads the stream anyway.
class WebosRetryPolicy {
  /// Creates a policy.
  const WebosRetryPolicy({
    required this.maxAttempts,
    this.delay = const Duration(seconds: 2),
  });

  /// How many times in a row to load again, at least 1. The count starts over
  /// once a load has played for 10 seconds without a seek.
  final int maxAttempts;

  /// The wait before the first attempt. It doubles for each further one, up to
  /// a minute (or [delay] if that is longer).
  final Duration delay;

  static const Duration _longest = Duration(minutes: 1);

  /// The wait before [attempt], which counts from 1.
  @internal
  Duration delayFor(int attempt) {
    Duration wait = delay;
    for (int i = 1; i < attempt && wait < _longest; i++) {
      wait *= 2;
      if (wait > _longest) return _longest;
      if (wait == Duration.zero) return wait;
    }
    return wait;
  }
}

/// Holds options between `WebosVideoPlayer.configureSource` and player
/// creation. Each entry is handed out once.
class SourceRegistry {
  final Map<String, WebosSourceOptions> _byUri = <String, WebosSourceOptions>{};

  /// Stores [options] for [uri], replacing earlier ones.
  void set(String uri, WebosSourceOptions options) {
    final Size? max = options.maxVideoSize;
    if (max != null && !(max.isFinite && max.width >= 1 && max.height >= 1)) {
      throw ArgumentError.value(max, 'maxVideoSize', 'must be a pixel size');
    }
    final Duration? start = options.startPosition;
    if (start != null && start.isNegative) {
      throw ArgumentError.value(start, 'startPosition', 'must not be negative');
    }
    final WebosRetryPolicy? retry = options.retry;
    if (retry != null && (retry.maxAttempts < 1 || retry.delay.isNegative)) {
      throw ArgumentError.value(
        retry,
        'retry',
        'needs maxAttempts of at least 1 and a delay that is not negative',
      );
    }
    _byUri[_key(uri)] = options;
  }

  /// `VideoPlayerController.networkUrl` takes a [Uri], and parsing changes some
  /// URLs: `%2f` to `%2F`, a host in capitals, a space, a default port.
  static String _key(String uri) => Uri.tryParse(uri)?.toString() ?? uri;

  /// Returns and forgets the options for [uri].
  WebosSourceOptions? take(String uri) => _byUri.remove(_key(uri));
}
