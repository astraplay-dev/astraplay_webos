import 'dart:ui';

import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'tracks.dart';

/// A native event: the [VideoEvent] for `video_player`, plus the webOS-only
/// data the platform implementation acts on.
class ParsedEvent {
  /// Creates a parsed event.
  const ParsedEvent(
    this.video, {
    this.size,
    this.audioTracks,
    this.subtitleTracks,
    this.videoTracks,
    this.rendition,
    this.mediaId,
    this.pipelineLoaded,
    this.failed = false,
    this.playedUntilNetworkError,
    this.stream,
    this.speedRefused,
  });

  /// The event to hand to `video_player`.
  final VideoEvent video;

  /// The size the platform says is playing, on `videoSize` and `initialized`.
  /// Empty on `initialized` while the platform has not told it; [video] may then
  /// have the size of a track.
  final Size? size;

  /// Audio tracks, on `initialized`.
  final List<WebosMediaTrack>? audioTracks;

  /// Subtitle tracks, on `initialized`.
  final List<WebosMediaTrack>? subtitleTracks;

  /// Video renditions, on `initialized`.
  final List<WebosVideoRendition>? videoTracks;

  /// The rendition playing now, on `videoInfo`.
  final WebosVideoRendition? rendition;

  /// The media server's id for the current pipeline.
  final String? mediaId;

  /// True when a pipeline loaded, false when it takes no more calls. False
  /// does not mean that it has let go of its window.
  final bool? pipelineLoaded;

  /// True when the platform destroyed the player after an error.
  final bool failed;

  /// Set for a network error that native did not report, because retrying is
  /// on: how long it had played since its last load or seek. The pipeline is
  /// unloaded, the player is kept.
  final Duration? playedUntilNetworkError;

  /// What native knows about the stream, on `initialized` and `streamInfo`.
  /// `seekable` is null if the platform did not say, `duration` while the stream
  /// is live or if none is known.
  final ({bool live, bool? seekable, Duration? duration})? stream;

  /// Set when the platform took a playback speed and refused it afterwards:
  /// that speed, and the one that counts again.
  final ({double refused, double speed})? speedRefused;
}

final VideoEvent _unknown = VideoEvent(eventType: VideoEventType.unknown);

/// See `WebosVideoPlayer.liveDuration`. Long enough for a position counted from
/// 1970, short enough to be exact as a double.
///
/// `seekTo` never sends it to native. A position somewhat before it, from a
/// rewind after the end, is limited to the real duration there and in native.
const Duration kLiveDuration = Duration(days: 36500);

({bool live, bool? seekable, Duration? duration}) _streamInfo(
  Map<Object?, Object?> raw,
) {
  final bool live = raw['live'] == true;
  final int ms = (raw['duration'] as num?)?.toInt() ?? 0;
  return (
    live: live,
    seekable: raw['seekable'] as bool?,
    duration: live || ms <= 0 ? null : Duration(milliseconds: ms),
  );
}

/// Parses one map from the native event channel.
ParsedEvent parseNativeEvent(Object? raw) {
  if (raw is! Map) return ParsedEvent(_unknown);
  switch (raw['event']) {
    case 'initialized':
      final size = Size(
        (raw['width'] as num?)?.toDouble() ?? 0,
        (raw['height'] as num?)?.toDouble() ?? 0,
      );
      return ParsedEvent(
        VideoEvent(
          eventType: VideoEventType.initialized,
          duration: raw['live'] == true
              ? kLiveDuration
              : Duration(milliseconds: (raw['duration'] as num?)?.toInt() ?? 0),
          size: size,
          rotationCorrection: (raw['rotationCorrection'] as num?)?.toInt() ?? 0,
        ),
        size: raw['sizeFromTracks'] == true ? Size.zero : size,
        audioTracks: WebosMediaTrack.listFrom(raw['audioTracks']),
        subtitleTracks: WebosMediaTrack.listFrom(raw['subtitleTracks']),
        videoTracks: WebosVideoRendition.listFrom(raw['videoTracks']),
        stream: _streamInfo(raw),
      );
    case 'streamInfo':
      // webOS only: a later load, or a late event, told something else.
      return ParsedEvent(_unknown, stream: _streamInfo(raw));
    case 'videoSize':
      // webOS only: the size became known or changed after `initialized`.
      return ParsedEvent(
        _unknown,
        size: Size(
          (raw['width'] as num?)?.toDouble() ?? 0,
          (raw['height'] as num?)?.toDouble() ?? 0,
        ),
      );
    case 'videoInfo':
      // webOS only: what the platform says is playing.
      return ParsedEvent(_unknown, rendition: WebosVideoRendition.from(raw));
    case 'completed':
      return ParsedEvent(VideoEvent(eventType: VideoEventType.completed));
    case 'bufferingStart':
      return ParsedEvent(VideoEvent(eventType: VideoEventType.bufferingStart));
    case 'bufferingEnd':
      return ParsedEvent(VideoEvent(eventType: VideoEventType.bufferingEnd));
    case 'isPlayingStateUpdate':
      return ParsedEvent(
        VideoEvent(
          eventType: VideoEventType.isPlayingStateUpdate,
          isPlaying: raw['isPlaying'] as bool?,
        ),
      );
    case 'mediaId':
      return ParsedEvent(_unknown, mediaId: raw['mediaId'] as String?);
    case 'onLoaded':
      return ParsedEvent(_unknown, pipelineLoaded: true);
    case 'onUnloaded':
      return ParsedEvent(_unknown, pipelineLoaded: false);
    case 'onError':
      return ParsedEvent(_unknown, failed: true);
    case 'networkError':
      return ParsedEvent(
        _unknown,
        playedUntilNetworkError: Duration(
          milliseconds: (raw['played'] as num?)?.toInt() ?? 0,
        ),
      );
    case 'speedRefused':
      return ParsedEvent(
        _unknown,
        speedRefused: (
          refused: (raw['refused'] as num).toDouble(),
          speed: (raw['speed'] as num).toDouble(),
        ),
      );
    default:
      return ParsedEvent(_unknown);
  }
}
