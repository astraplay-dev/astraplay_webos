// Compile check for the code snippets in README.md and doc/. These functions are
// never called: the test only proves the snippets type-check against the public
// API. The one exception is the page of doc/player-page.md, whose Back handling
// is tested.
import 'dart:async';

import 'package:astraplay_webos/astraplay_webos.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player/video_player.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart'
    show
        VideoCreationOptions,
        VideoEvent,
        VideoEventType,
        VideoPlayerPlatform,
        VideoViewOptions;

Future<Uint8List> fetchLicense(Uint8List challenge) async => challenge;

Future<Map<String, dynamic>?> callLuna(
  String uri,
  Map<String, dynamic> payload,
) async => null;

// ignore: unused_element
Future<void> _source(String url) async {
  if (WebosVideoPlayer.isActive) {
    // One call with everything: a second one would replace it.
    WebosVideoPlayer.configureSource(
      url,
      WebosSourceOptions(
        drm: WebosDrmConfig(
          scheme: WebosDrmScheme.widevine,
          licenseCallback: (Uint8List challenge) => fetchLicense(challenge),
        ),
        startPosition: const Duration(minutes: 12),
        retry: const WebosRetryPolicy(maxAttempts: 3),
      ),
    );
  }
  final controller = VideoPlayerController.networkUrl(Uri.parse(url));
  await controller.initialize();
  await controller.dispose();
}

// ignore: unused_element
void _quickStart() {
  final controller = VideoPlayerController.networkUrl(
    Uri.parse('https://test-streams.mux.dev/x36xhzz/x36xhzz.m3u8'),
  );
  runApp(
    MaterialApp(
      home: Scaffold(
        backgroundColor: Colors.transparent, // The video is behind it.
        body: VideoPlayer(controller), // Fills the screen.
      ),
    ),
  );
  controller.initialize().then((_) => controller.play());
}

// ignore: unused_element
void _licenseServer(String url) {
  WebosVideoPlayer.configureSource(
    url,
    const WebosSourceOptions(
      drm: WebosDrmConfig(
        scheme: WebosDrmScheme.playReady,
        licenseServerUrl: 'https://licence.example.com/playready',
      ),
    ),
  );
}

// ignore: unused_element
void _log() {
  WebosVideoPlayer.verboseLogging = true;
}

// ignore: unused_element
Future<void> _speed(VideoPlayerController controller) async {
  final double before = controller.value.playbackSpeed;
  try {
    await controller.setPlaybackSpeed(1.5);
  } on PlatformException {
    await controller.setPlaybackSpeed(before);
  }
}

// ignore: unused_element
Future<void> _tracks(VideoPlayerController controller) async {
  if (controller.isAudioTrackSupportAvailable()) {
    final List<VideoAudioTrack> tracks = await controller.getAudioTracks();
    if (tracks.length > 1) await controller.selectAudioTrack(tracks[1].id);
  }
  final List<WebosMediaTrack> subs = WebosVideoPlayer.subtitleTracks(
    controller,
  );
  if (subs.isNotEmpty) {
    await WebosVideoPlayer.selectSubtitleTrack(controller, subs.first.index);
    await WebosVideoPlayer.setSubtitleEnabled(controller, true);
    await WebosVideoPlayer.setSubtitleSync(
      controller,
      const Duration(milliseconds: 250),
    );
  }
}

// ignore: unused_element
Future<void> _subtitles(VideoPlayerController controller) async {
  await WebosVideoPlayer.setSubtitleSource(
    controller,
    Uri.parse('https://example.com/movie.en.smi'),
    preferredEncodings: 'UTF-8',
  );
  await WebosVideoPlayer.setSubtitleEnabled(controller, true);
  await WebosVideoPlayer.setSubtitleStyle(
    controller,
    const WebosSubtitleStyle(color: WebosSubtitleColor.yellow, fontSize: 3),
  );
  await WebosVideoPlayer.selectExternalSubtitle(controller);
}

// ignore: unused_element
Future<void> _quality(VideoPlayerController controller) async {
  final List<VideoTrack> qualities = await controller.getVideoTracks();
  if (qualities.isNotEmpty) await controller.selectVideoTrack(qualities.first);
  await controller.selectVideoTrack(null); // adaptive again
  final WebosVideoRendition? now = WebosVideoPlayer.currentRendition(
    controller,
  );
  debugPrint('playing ${now?.height}p');
}

// ignore: unused_element
void _limit(String url) {
  WebosVideoPlayer.configureSource(
    url,
    const WebosSourceOptions(maxVideoSize: Size(1280, 720)),
  );
}

// ignore: unused_element
Future<void> _live(VideoPlayerController controller) async {
  if (WebosVideoPlayer.isLive(controller)) {
    debugPrint('live, seekable: ${WebosVideoPlayer.isSeekable(controller)}');
    await WebosVideoPlayer.seekToLiveEdge(
      controller,
    ); // Loads the stream again.
  } else {
    debugPrint('duration: ${WebosVideoPlayer.duration(controller)}');
  }
}

// ignore: unused_element
Future<void> _mute(VideoPlayerController controller) async {
  WebosVideoPlayer.lunaCall = (String uri, Map<String, dynamic> payload) =>
      callLuna(uri, payload);
  await controller.setVolume(0);
}

// The page of doc/player-page.md.

class PlayerPage extends StatefulWidget {
  const PlayerPage({super.key, required this.url});
  final String url;

  @override
  State<PlayerPage> createState() => _PlayerPageState();
}

class _PlayerPageState extends State<PlayerPage> {
  late final VideoPlayerController _controller;
  String? _error;

  @override
  void initState() {
    super.initState();
    _controller = VideoPlayerController.networkUrl(Uri.parse(widget.url))
      ..addListener(_onPlayer);
    _start();
  }

  Future<void> _start() async {
    try {
      await _controller.initialize();
      // Back may have closed the page while the video was loading.
      if (!mounted) return;
      setState(() {});
      await _controller.play();
    } catch (e) {
      if (mounted) setState(() => _error ??= '$e');
    }
  }

  /// An error can also come while the video plays.
  void _onPlayer() {
    if (mounted && _controller.value.hasError) {
      setState(() => _error = _controller.value.errorDescription);
    }
  }

  @override
  void dispose() {
    _controller.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => Scaffold(
    backgroundColor: Colors.transparent,
    // The remote's Back key. Flutter does not pop a page on it by itself.
    body: CallbackShortcuts(
      bindings: <ShortcutActivator, VoidCallback>{
        const SingleActivator(
          LogicalKeyboardKey.escape,
          includeRepeats: false,
        ): () =>
            Navigator.of(context).maybePop(),
        const SingleActivator(
          LogicalKeyboardKey.goBack,
          includeRepeats: false,
        ): () =>
            Navigator.of(context).maybePop(),
      },
      child: Focus(
        autofocus: true,
        child: Center(
          child: _error != null
              ? Text('Cannot play this video.\n$_error')
              : _controller.value.isInitialized
              ? AspectRatio(
                  aspectRatio: _controller.value.aspectRatio,
                  child: VideoPlayer(_controller),
                )
              : const SizedBox.shrink(),
        ),
      ),
    ),
  );
}

/// A backend that reports only what a test puts in [events].
class _IdleBackend extends VideoPlayerPlatform {
  final StreamController<VideoEvent> events = StreamController<VideoEvent>();

  @override
  Future<void> init() async {}

  @override
  Future<int?> createWithOptions(VideoCreationOptions options) async => 1;

  @override
  Stream<VideoEvent> videoEventsFor(int playerId) => events.stream;

  @override
  Future<void> dispose(int playerId) async {}

  @override
  Future<void> setLooping(int playerId, bool looping) async {}

  @override
  Future<void> setVolume(int playerId, double volume) async {}

  @override
  Future<void> setPlaybackSpeed(int playerId, double speed) async {}

  @override
  Future<void> play(int playerId) async {}

  @override
  Future<void> pause(int playerId) async {}

  @override
  Future<Duration> getPosition(int playerId) async => Duration.zero;

  @override
  Widget buildViewWithOptions(VideoViewOptions options) =>
      const SizedBox.expand();
}

void main() {
  test('README and doc snippets compile', () {
    expect(WebosVideoPlayer.isActive, isFalse);
  });

  // Back is Escape on the native embedder and GoBack in the web runtime.
  for (final key in <LogicalKeyboardKey>[
    LogicalKeyboardKey.escape,
    LogicalKeyboardKey.goBack,
  ]) {
    testWidgets('the player page leaves on ${key.debugName}', (tester) async {
      VideoPlayerPlatform.instance = _IdleBackend();
      final navigator = GlobalKey<NavigatorState>();
      await tester.pumpWidget(
        MaterialApp(navigatorKey: navigator, home: const Text('home')),
      );
      navigator.currentState!.push(
        MaterialPageRoute<void>(
          builder: (_) => const PlayerPage(url: 'https://a/video.mp4'),
        ),
      );
      await tester.pumpAndSettle();
      expect(find.byType(PlayerPage), findsOneWidget);

      // The test key tables know GoBack only as the web's Browser Back.
      final isEscape = key == LogicalKeyboardKey.escape;
      await tester.sendKeyEvent(
        key,
        platform: isEscape ? 'linux' : 'web',
        physicalKey: isEscape
            ? PhysicalKeyboardKey.escape
            : PhysicalKeyboardKey.browserBack,
      );
      await tester.pumpAndSettle();
      expect(find.byType(PlayerPage), findsNothing);
      expect(find.text('home'), findsOneWidget);
    });
  }

  for (final playing in <bool>[false, true]) {
    testWidgets('the player page shows an error '
        '${playing ? 'while playing' : 'before the video is ready'}', (
      tester,
    ) async {
      final backend = _IdleBackend();
      VideoPlayerPlatform.instance = backend;
      await tester.pumpWidget(
        const MaterialApp(home: PlayerPage(url: 'https://a/video.mp4')),
      );
      await tester.pump();
      if (playing) {
        backend.events.add(
          VideoEvent(
            eventType: VideoEventType.initialized,
            duration: const Duration(minutes: 1),
            size: const Size(1280, 720),
          ),
        );
        await tester.pump();
        await tester.pump();
        expect(find.byType(VideoPlayer), findsOneWidget);
      }
      backend.events.addError(
        PlatformException(code: 'x', message: '401 not found'),
      );
      await tester.pump();
      await tester.pump();
      expect(find.byType(VideoPlayer), findsNothing);
      expect(find.textContaining('401 not found'), findsOneWidget);
      await tester.pumpWidget(const SizedBox());
      await tester.pump();
    });
  }
}
