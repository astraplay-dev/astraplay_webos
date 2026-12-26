import 'dart:ui';

import 'package:astraplay_webos/src/events.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

void main() {
  test('initialized carries duration, size and tracks', () {
    final e = parseNativeEvent({
      'event': 'initialized',
      'duration': 60000,
      'width': 1920,
      'height': 800,
      'audioTracks': [
        {'language': 'en', 'trackId': 'a'},
      ],
      'subtitleTracks': <Object?>[],
    });
    expect(e.video.eventType, VideoEventType.initialized);
    expect(e.video.duration, const Duration(minutes: 1));
    expect(e.size, const Size(1920, 800));
    expect(e.audioTracks!.single.language, 'en');
    expect(e.subtitleTracks, isEmpty);
  });

  test('initialized carries the video tracks; missing fields stay null', () {
    final e = parseNativeEvent({
      'event': 'initialized',
      'videoTracks': [
        {
          'width': 1920,
          'height': 1080,
          'bitrate': 6000000,
          'frameRate': 29.97,
          'codec': 'h264',
        },
        {'height': 720, 'width': 0, 'codec': ''},
      ],
    });
    final [full, partial] = e.videoTracks!;
    expect((full.width, full.height), (1920, 1080));
    expect(full.bitrate, 6000000);
    expect(full.frameRate, 29.97);
    expect(full.codec, 'h264');
    expect(partial.height, 720);
    // Absent, or a value that cannot be real: unknown, never zero.
    expect(partial.width, isNull);
    expect(partial.bitrate, isNull);
    expect(partial.frameRate, isNull);
    expect(partial.codec, isNull);
  });

  test('videoInfo carries the current rendition', () {
    final e = parseNativeEvent({
      'event': 'videoInfo',
      'width': 1280,
      'height': 720,
      'bitrate': 2500000,
    });
    expect(e.video.eventType, VideoEventType.unknown);
    expect(e.size, isNull);
    expect(e.rendition!.height, 720);
    expect(e.rendition!.bitrate, 2500000);
    expect(e.rendition!.frameRate, isNull);
  });

  test('videoSize carries the new size and nothing for video_player', () {
    final e = parseNativeEvent({
      'event': 'videoSize',
      'width': 1280,
      'height': 720,
    });
    expect(e.size, const Size(1280, 720));
    expect(e.audioTracks, isNull);
    expect(e.video.eventType, VideoEventType.unknown);
  });

  test('webOS extras surface as fields on an unknown VideoEvent', () {
    expect(
      parseNativeEvent({'event': 'mediaId', 'mediaId': '_x'}).mediaId,
      '_x',
    );
    expect(parseNativeEvent({'event': 'onLoaded'}).pipelineLoaded, true);
    expect(parseNativeEvent({'event': 'onUnloaded'}).pipelineLoaded, false);
    expect(parseNativeEvent({'event': 'onError'}).failed, true);
  });

  test('playing state and unknown events', () {
    expect(
      parseNativeEvent({
        'event': 'isPlayingStateUpdate',
        'isPlaying': true,
      }).video.isPlaying,
      true,
    );
    expect(
      parseNativeEvent({'event': 'nope'}).video.eventType,
      VideoEventType.unknown,
    );
    expect(parseNativeEvent('garbage').video.eventType, VideoEventType.unknown);
  });
}
