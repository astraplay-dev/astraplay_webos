/// Video player for Flutter on LG webOS TV.
///
/// Add this package next to `video_player` and use `VideoPlayerController` as
/// usual. [WebosVideoPlayer] adds DRM, subtitles, video
/// quality and mute.
library;

export 'src/drm.dart';
export 'src/facade.dart';
export 'src/platform.dart' show WebosVideoPlayerPlatform;
export 'src/source_options.dart' show WebosRetryPolicy, WebosSourceOptions;
export 'src/stream_audio.dart' show LunaCall;
export 'src/subtitle_style.dart';
export 'src/tracks.dart';
