import 'dart:async';
import 'dart:io' show Platform;

import 'package:astraplay/astraplay.dart';
import 'package:astraplay_webos/astraplay_webos.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/painting.dart' show Size;
import 'package:video_player/video_player.dart';

/// What `WebosVideoPlayer.configureSource` is given. It counts when a player is
/// made, so the menu opens the video again after a change.
class LoadOptions {
  const LoadOptions({
    this.start = false,
    this.retry = false,
    this.maxSize = false,
    this.lowDelay = false,
  });

  final bool start, retry, maxSize, lowDelay;

  WebosSourceOptions toSource(WebosDrmConfig? drm) => WebosSourceOptions(
    drm: drm,
    startPosition: start ? const Duration(minutes: 2) : null,
    retry: retry ? const WebosRetryPolicy(maxAttempts: 3) : null,
    maxVideoSize: maxSize ? const Size(1280, 720) : null,
    lowDelayMode: lowDelay,
  );
}

/// The menu with every feature that the example's streams alone do not show.
/// Listen to it to rebuild the player.
class DebugMenu extends ChangeNotifier {
  DebugMenu(this.controller, {required this.options, required this.onReopen});

  final VideoPlayerController controller;
  final LoadOptions options;

  /// Opens the video again with other options.
  final ValueChanged<LoadOptions> onReopen;

  /// The last choice and what came of it, for the screen.
  String note = '';

  /// A subtitle file on a server, for example
  /// `--dart-define=SUBTITLE_URL=https://example.com/en.smi`.
  static const String subtitleUrl = String.fromEnvironment('SUBTITLE_URL');

  List<VideoTrack> _video = const <VideoTrack>[];
  List<VideoAudioTrack> _audio = const <VideoAudioTrack>[];
  final Map<String, String> _chosen = <String, String>{
    'subtitles': 'off',
    'delay': '0',
    'speed': '1.0',
  };
  bool _disposed = false;

  @override
  void dispose() {
    _disposed = true;
    super.dispose();
  }

  /// Reads the track lists. Call it once the player is initialized.
  Future<void> load() async {
    if (controller.isVideoTrackSupportAvailable()) {
      _video = await controller.getVideoTracks();
    }
    if (_disposed) return;
    if (controller.isAudioTrackSupportAvailable()) {
      _audio = await controller.getAudioTracks();
    }
    if (_disposed) return;
    for (final VideoTrack t in _video) {
      debugPrint(
        '[player] video track ${t.id}: ${t.width}x${t.height} '
        '${t.bitrate} ${t.frameRate} ${t.codec}',
      );
    }
    notifyListeners();
  }

  /// A subtitle file of this app, where the TV has unpacked it.
  static Uri _bundled(String name) => Uri.file(
    '${Platform.environment['FLUTTER_ASSETS_PATH'] ?? ''}/assets/$name',
  );

  Future<void> _run(String what, Future<void> Function() action) async {
    try {
      await action();
      note = '$what: done';
    } catch (e) {
      note = '$what: $e';
    }
    debugPrint('[menu] $note');
    if (_disposed) return;
    if (!controller.value.isInitialized) return notifyListeners();
    await load();
  }

  PlayerMenuSection _section(
    String id,
    String title,
    Map<String, String> labels,
    Future<void> Function(String id) onSelect, {
    String? selected,
  }) => PlayerMenuSection(
    id: id,
    title: title,
    selectedId: selected ?? _chosen[id],
    options: <PlayerMenuOption>[
      for (final MapEntry(:key, :value) in labels.entries)
        PlayerMenuOption(id: key, label: value),
    ],
    onSelect: (PlayerMenuOption o) => _run('$title: ${o.label}', () async {
      await onSelect(o.id);
      _chosen[id] = o.id;
    }),
  );

  /// The sections to show now.
  List<PlayerMenuSection> get sections {
    final VideoPlayerController c = controller;
    if (!WebosVideoPlayer.isActive || !c.value.isInitialized) {
      return <PlayerMenuSection>[
        _loadOptions(),
        if (WebosVideoPlayer.isActive) _eventLog(),
      ];
    }
    final int? height = WebosVideoPlayer.currentRendition(c)?.height;
    return <PlayerMenuSection>[
      if (WebosVideoPlayer.isLive(c))
        _section('live', 'Live', const <String, String>{
          'edge': 'Jump to live',
        }, (_) => WebosVideoPlayer.seekToLiveEdge(c)),
      if (_video.isNotEmpty)
        _section(
          'quality',
          height == null ? 'Quality' : 'Quality (now ${height}p)',
          <String, String>{
            'auto': 'Auto',
            for (final VideoTrack t in _video)
              t.id: '${t.height ?? '?'}p, ${t.bitrate ?? '?'}',
          },
          (String id) => c.selectVideoTrack(
            id == 'auto' ? null : _video.firstWhere((t) => t.id == id),
          ),
          selected: _video.where((t) => t.isSelected).firstOrNull?.id ?? 'auto',
        ),
      _section(
        'audio',
        'Audio',
        <String, String>{
          for (final VideoAudioTrack t in _audio)
            t.id: '${t.id}: ${t.language ?? 'no language'}',
        },
        c.selectAudioTrack,
        selected: _audio.where((t) => t.isSelected).firstOrNull?.id,
      ),
      _section('subtitles', 'Subtitles', <String, String>{
        'off': 'Off',
        for (final WebosMediaTrack t in WebosVideoPlayer.subtitleTracks(c))
          'track ${t.index}':
              '${t.index}: ${t.language.isEmpty ? 'no language' : t.language}',
        'sample.smi': 'SMI file of this app',
        'sample.vtt': 'WebVTT file of this app',
        if (subtitleUrl.isNotEmpty) 'url': 'File at SUBTITLE_URL',
        'external': 'Also select the file',
      }, _selectSubtitles),
      _section(
        'colour',
        'Subtitle colour',
        <String, String>{
          for (final WebosSubtitleColor v in WebosSubtitleColor.values)
            v.name: v.name,
        },
        (String id) => WebosVideoPlayer.setSubtitleStyle(
          c,
          WebosSubtitleStyle(color: WebosSubtitleColor.values.byName(id)),
        ),
      ),
      _section(
        'size',
        'Subtitle size',
        _levels(WebosSubtitleStyle.minFontSize, WebosSubtitleStyle.maxFontSize),
        (String id) => WebosVideoPlayer.setSubtitleStyle(
          c,
          WebosSubtitleStyle(fontSize: int.parse(id)),
        ),
      ),
      _section(
        'position',
        'Subtitle position',
        _levels(WebosSubtitleStyle.minPosition, WebosSubtitleStyle.maxPosition),
        (String id) => WebosVideoPlayer.setSubtitleStyle(
          c,
          WebosSubtitleStyle(position: int.parse(id)),
        ),
      ),
      _section(
        'delay',
        'Subtitle delay',
        const <String, String>{'0': 'None', '2000': '2 seconds'},
        (String id) => WebosVideoPlayer.setSubtitleSync(
          c,
          Duration(milliseconds: int.parse(id)),
        ),
      ),
      _section('speed', 'Speed', const <String, String>{
        '1.0': 'Normal',
        '1.5': '1.5x',
      }, _setSpeed),
      _loadOptions(),
      _eventLog(),
    ];
  }

  /// The `event[slot]: {...}` lines of the native log. The first events come
  /// while a video loads: open it again after turning this on.
  PlayerMenuSection _eventLog() => _section(
    'log',
    'Event log',
    const <String, String>{'off': 'Off', 'on': 'On'},
    (String id) async => WebosVideoPlayer.verboseLogging = id == 'on',
    selected: WebosVideoPlayer.verboseLogging ? 'on' : 'off',
  );

  static Map<String, String> _levels(int from, int to) => <String, String>{
    for (int i = from; i <= to; i++) '$i': '$i',
  };

  /// The stock controller keeps a refused speed and sends it with every play().
  Future<void> _setSpeed(String id) async {
    final double before = controller.value.playbackSpeed;
    try {
      await controller.setPlaybackSpeed(double.parse(id));
    } catch (_) {
      await controller.setPlaybackSpeed(before);
      rethrow;
    }
  }

  Future<void> _selectSubtitles(String id) async {
    final VideoPlayerController c = controller;
    if (id == 'off') return WebosVideoPlayer.setSubtitleEnabled(c, false);
    if (id == 'external') return WebosVideoPlayer.selectExternalSubtitle(c);
    if (id.startsWith('track ')) {
      await WebosVideoPlayer.selectSubtitleTrack(c, int.parse(id.substring(6)));
    } else {
      await WebosVideoPlayer.setSubtitleSource(
        c,
        id == 'url' ? Uri.parse(subtitleUrl) : _bundled(id),
        preferredEncodings: 'UTF-8',
      );
    }
    await WebosVideoPlayer.setSubtitleEnabled(c, true);
  }

  PlayerMenuSection _loadOptions() {
    final LoadOptions o = options;
    String label(String text, bool on) => '$text: ${on ? 'on' : 'off'}';
    final Map<String, (String, LoadOptions Function())> choices =
        <String, (String, LoadOptions Function())>{
          'same': ('Same options', () => o),
          'start': (
            label('Start at 2:00', o.start),
            () => LoadOptions(
              start: !o.start,
              retry: o.retry,
              maxSize: o.maxSize,
              lowDelay: o.lowDelay,
            ),
          ),
          'retry': (
            label('Retry network errors', o.retry),
            () => LoadOptions(
              start: o.start,
              retry: !o.retry,
              maxSize: o.maxSize,
              lowDelay: o.lowDelay,
            ),
          ),
          'max': (
            label('At most 1280x720', o.maxSize),
            () => LoadOptions(
              start: o.start,
              retry: o.retry,
              maxSize: !o.maxSize,
              lowDelay: o.lowDelay,
            ),
          ),
          'delay': (
            label('Low delay mode', o.lowDelay),
            () => LoadOptions(
              start: o.start,
              retry: o.retry,
              maxSize: o.maxSize,
              lowDelay: !o.lowDelay,
            ),
          ),
        };
    return PlayerMenuSection(
      id: 'load',
      title: 'Open again with',
      options: <PlayerMenuOption>[
        for (final MapEntry(:key, :value) in choices.entries)
          PlayerMenuOption(id: key, label: value.$1),
      ],
      onSelect: (PlayerMenuOption option) => onReopen(choices[option.id]!.$2()),
    );
  }
}
