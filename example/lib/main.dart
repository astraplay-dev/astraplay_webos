import 'dart:async';

import 'package:astraplay/astraplay.dart';
import 'package:astraplay_webos/astraplay_webos.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:video_player/video_player.dart';

import 'ads_page.dart';
import 'debug_menu.dart';

/// One stream of the list.
class Scenario {
  const Scenario(
    this.title,
    this.url, {
    this.drm,
    this.looping = false,
    this.httpHeaders = const <String, String>{},
  });
  final String title;
  final String url;
  final WebosDrmConfig? drm;
  final bool looping;

  /// What the controller is given. The player reads the `payload` entry only.
  final Map<String, String> httpHeaders;
}

// Public test streams. All answered on 2026-12-23, the two MP4 files on
// 2026-12-24. The films "Big Buck Bunny" (Mux) and "Tears of Steel" (Widevine)
// are by the Blender Foundation (CC BY 3.0).
const List<Scenario> scenarios = <Scenario>[
  // Mux's public stream for testing players.
  Scenario(
    'HLS (Mux test stream)',
    'https://test-streams.mux.dev/x36xhzz/x36xhzz.m3u8',
  ),
  // Google's sample ad video, 60 seconds long.
  Scenario(
    'MP4 (Google sample ad)',
    'https://storage.googleapis.com/gvabox/media/samples/stock.mp4',
  ),
  // The butterfly video of Flutter's documentation, 7.5 seconds long (CC0).
  Scenario(
    'MP4 looping (short clip)',
    'https://flutter.github.io/assets-for-api-docs/assets/videos/butterfly.mp4',
    looping: true,
  ),
  // One of Apple's example streams for testing HLS players.
  Scenario(
    'HLS with audio and subtitle tracks (Apple BipBop)',
    'https://devstreaming-cdn.apple.com/videos/streaming/examples/bipbop_16x9/bipbop_16x9_variant.m3u8',
  ),
  // Unified Streaming's public demo channel.
  Scenario(
    'Live HLS (Unified Streaming demo)',
    'https://demo.unified-streaming.com/k8s/live/stable/live.isml/.m3u8',
  ),
  // The DASH Industry Forum's live simulator.
  Scenario(
    'Live DASH (DASH-IF simulator)',
    'https://livesim2.dashif.org/livesim2/testpic_2s/Manifest.mpd',
  ),
  // Google's Widevine test asset and test licence server.
  Scenario(
    'Widevine DASH (Google test asset)',
    'https://storage.googleapis.com/wvmedia/cenc/h264/tears/tears.mpd',
    drm: WebosDrmConfig(
      scheme: WebosDrmScheme.widevine,
      licenseServerUrl:
          'https://proxy.uat.widevine.com/proxy?provider=widevine_test',
    ),
  ),
  // The .invalid domain never resolves, so this must fail.
  Scenario('Invalid URL (error path)', 'https://media.invalid/missing.m3u8'),
  // One of Mux's hls.js test streams: ads spliced into a film by a server.
  Scenario(
    'HLS with ad breaks (EXT-X-DISCONTINUITY)',
    'https://test-streams.mux.dev/dai-discontinuity-deltatre/manifest.m3u8',
  ),
  // Apple's example stream with HDR, Dolby Vision and Dolby Atmos. The first
  // two are one quality of its video, so they have no sound.
  Scenario(
    'HDR10 1080p, no sound (Apple)',
    '$_apple/Job8208634a-0add-4223-9782-600c14a70339-139240443-'
        'hls_bundle_hdrhls785_hdr10plus/prog_index.m3u8',
  ),
  Scenario(
    'Dolby Vision 1080p, no sound (Apple)',
    '$_apple/Job2dae5735-d6ca-48ca-91be-0ec0bead535c-107702578-'
        'hls_bundle_hdrhls785_dolbyvision/prog_index.m3u8',
  ),
  Scenario('Dolby Atmos and HDR qualities (Apple)', '$_apple/main.m3u8'),
];

const String _apple =
    'https://devstreaming-cdn.apple.com/videos/streaming/examples/adv_dv_atmos';

/// A stream of your own, for what needs your server or a stream that has no
/// public copy.
const String ownUrl = String.fromEnvironment('OWN_URL');

/// The TV's load option for [ownUrl], as JSON: the `payload` header.
const String ownPayload = String.fromEnvironment('OWN_PAYLOAD');

/// Whether the native log, with the TV's player events, is printed from the
/// start; the menu can turn this on and off too.
const bool verboseLog = bool.fromEnvironment('VERBOSE_LOG');

/// The list's streams: [scenarios], and your own when [url] is not empty.
List<Scenario> listedScenarios({
  String url = ownUrl,
  String payload = ownPayload,
}) => <Scenario>[
  ...scenarios,
  if (url.isNotEmpty)
    Scenario(
      'Your stream (OWN_URL)',
      url,
      httpHeaders: <String, String>{if (payload.isNotEmpty) 'payload': payload},
    ),
];

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  WebosVideoPlayer.verboseLogging = verboseLog;
  // On every screen: a held Back goes on after the player has closed.
  HardwareKeyboard.instance.addHandler(_logKey);
  runApp(const ExampleApp());
}

class ExampleApp extends StatelessWidget {
  const ExampleApp({super.key});

  @override
  Widget build(BuildContext context) => MaterialApp(
    title: 'astraplay_webos',
    theme: ThemeData.dark(useMaterial3: true),
    home: const ScenarioList(),
  );
}

/// Handles the remote's Back key for the screen below it.
///
/// With `"disableBackHistoryAPI": true` Back arrives as Escape (native
/// embedder) or GoBack (web runtime), and Flutter does not pop a normal page
/// on Escape, so without this a screen could not be left. Back pops when
/// there is a route to pop. On the root screen it is left unhandled: that
/// decision belongs to the app. A real app calls `platformBack()` from LG's
/// `webos_navigation` package there, so webOS can close or background it;
/// the example does not, to avoid a git dependency.
class BackKeyHandler extends StatelessWidget {
  const BackKeyHandler({
    super.key,
    required this.child,
    this.autofocus = false,
  });

  final Widget child;

  /// Set on screens with nothing else focusable, so keys reach this widget.
  final bool autofocus;

  @override
  Widget build(BuildContext context) => Focus(
    autofocus: autofocus,
    onKeyEvent: (FocusNode node, KeyEvent event) {
      final LogicalKeyboardKey key = event.logicalKey;
      if (key != LogicalKeyboardKey.escape &&
          key != LogicalKeyboardKey.goBack) {
        return KeyEventResult.ignored;
      }
      final NavigatorState navigator = Navigator.of(context);
      if (!navigator.canPop()) return KeyEventResult.ignored; // root
      if (event is KeyDownEvent) navigator.maybePop();
      return KeyEventResult.handled;
    },
    child: child,
  );
}

const List<(String, AdsPage)> _adPages = <(String, AdsPage)>[
  ('Video with ads (release the player)', AdsPage()),
  ('Video with ads (keep the player)', AdsPage(keepContent: true)),
  ('Video with ads, from 0:45', AdsPage(startAt: Duration(seconds: 45))),
];

class ScenarioList extends StatelessWidget {
  const ScenarioList({super.key});

  // No autofocus here: the first ListTile takes focus and its keys bubble up.
  @override
  Widget build(BuildContext context) => BackKeyHandler(
    child: Scaffold(
      appBar: AppBar(title: const Text('astraplay_webos')),
      body: ListView(
        children: <Widget>[
          for (final Scenario s in listedScenarios())
            ListTile(
              autofocus: s == scenarios.first,
              title: Text(s.title),
              subtitle: Text(
                s.url,
                maxLines: 1,
                overflow: TextOverflow.ellipsis,
              ),
              onTap: () => Navigator.of(context).push(
                MaterialPageRoute<void>(
                  builder: (_) => PlayerPage(scenario: s),
                ),
              ),
            ),
          for (final (String title, AdsPage page) in _adPages)
            ListTile(
              title: Text(title),
              subtitle: const Text('Ad breaks played by the app'),
              onTap: () => Navigator.of(
                context,
              ).push(MaterialPageRoute<void>(builder: (_) => page)),
            ),
          ListTile(
            title: const Text('Rapid switch test (30 swaps)'),
            subtitle: const Text('Alternates two players'),
            onTap: () => Navigator.of(
              context,
            ).push(MaterialPageRoute<void>(builder: (_) => const SwitchTest())),
          ),
        ],
      ),
    ),
  );
}

/// Logs every key: its name, and what the TV sends while a key is held.
bool _logKey(KeyEvent e) {
  final String kind = switch (e) {
    KeyDownEvent() => 'down',
    KeyRepeatEvent() => 'repeat',
    _ => 'up',
  };
  debugPrint(
    '[key] ${e.timeStamp.inMilliseconds} $kind '
    '${e.synthesized ? 'synthesized ' : ''}${e.logicalKey.debugName} '
    '0x${e.logicalKey.keyId.toRadixString(16)} '
    'physical=0x${e.physicalKey.usbHidUsage.toRadixString(16)}',
  );
  return false;
}

class PlayerPage extends StatefulWidget {
  const PlayerPage({
    super.key,
    required this.scenario,
    this.options = const LoadOptions(),
  });
  final Scenario scenario;
  final LoadOptions options;

  @override
  State<PlayerPage> createState() => _PlayerPageState();
}

class _PlayerPageState extends State<PlayerPage> {
  late final VideoPlayerController _c;
  late final DebugMenu _menu;
  String _status = 'loading';

  @override
  void initState() {
    super.initState();
    final Scenario s = widget.scenario;
    WebosVideoPlayer.configureSource(s.url, widget.options.toSource(s.drm));
    _c = VideoPlayerController.networkUrl(
      Uri.parse(s.url),
      httpHeaders: s.httpHeaders,
    );
    _menu = DebugMenu(_c, options: widget.options, onReopen: _reopen)
      ..addListener(_onMenu);
    _c.addListener(_onValue);
    unawaited(_start(s));
  }

  void _onMenu() => setState(() {});

  void _reopen(LoadOptions options) {
    unawaited(
      Navigator.of(context).pushReplacement(
        MaterialPageRoute<void>(
          builder: (_) =>
              PlayerPage(scenario: widget.scenario, options: options),
        ),
      ),
    );
  }

  // Back can arrive at any await; dispose() then disposes
  // the controller, so every step re-checks mounted.
  Future<void> _start(Scenario s) async {
    try {
      await _c.initialize();
      if (!mounted) return;
      await _c.setLooping(s.looping);
      if (!mounted) return;
      await _c.play();
      if (!mounted) return;
      debugPrint(
        '[player] initialized size=${_c.value.size} '
        'duration=${_c.value.duration}',
      );
      await _menu.load();
    } catch (e) {
      debugPrint('[player] start failed: $e');
      if (mounted) setState(() => _status = 'error: $e');
    }
  }

  void _onValue() {
    if (_c.value.hasError && mounted) {
      setState(() => _status = 'error: ${_c.value.errorDescription}');
    }
  }

  @override
  void dispose() {
    _c.removeListener(_onValue);
    _menu.dispose();
    debugPrint('[player] dispose');
    _c.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => Scaffold(
    backgroundColor: Colors.transparent,
    body: TvPlayerControls(
      handle: WebosPlaybackHandle(_c),
      onBack: () => Navigator.of(context).maybePop(),
      menu: _menu.sections,
      child: Stack(
        children: <Widget>[
          Center(
            child: _c.value.isInitialized
                ? AspectRatio(
                    aspectRatio: _c.value.aspectRatio,
                    child: VideoPlayer(_c),
                  )
                : Text(_status, style: const TextStyle(fontSize: 28)),
          ),
          PositionedDirectional(
            start: 48,
            top: 48,
            width: 700,
            child: Text(
              _menu.note,
              style: const TextStyle(fontSize: 20, color: Colors.white),
            ),
          ),
        ],
      ),
    ),
  );
}

/// The player for `TvPlayerControls`, which reads a zero duration as unknown or
/// live. On a live stream the controller's own duration is
/// [WebosVideoPlayer.liveDuration], also after the stream has ended.
final class WebosPlaybackHandle extends TvPlaybackHandle {
  WebosPlaybackHandle(this.controller);

  final VideoPlayerController controller;

  @override
  bool get isPlaying => controller.value.isPlaying;

  @override
  Duration get duration => _real(controller.value.duration);

  // When a live stream ends, the controller's position becomes its duration.
  @override
  Duration get position => _real(controller.value.position);

  Duration _real(Duration value) {
    if (value != WebosVideoPlayer.liveDuration) return value;
    try {
      return WebosVideoPlayer.duration(controller) ?? Duration.zero;
    } on StateError {
      // Disposed: the controller keeps its last value, and the player that
      // knew the real duration is gone.
      return Duration.zero;
    }
  }

  @override
  Future<void> play() => controller.play();

  @override
  Future<void> pause() => controller.pause();

  // A live stream has no seeking. The controller would show the target as its
  // position until the next update.
  @override
  Future<void> seekTo(Duration position) async {
    if (!controller.value.isInitialized) return;
    if (WebosVideoPlayer.isLive(controller)) return;
    await controller.seekTo(position);
  }

  @override
  void addListener(VoidCallback listener) => controller.addListener(listener);

  @override
  void removeListener(VoidCallback listener) =>
      controller.removeListener(listener);

  @override
  bool operator ==(Object other) =>
      other is WebosPlaybackHandle && other.controller == controller;

  @override
  int get hashCode => controller.hashCode;
}

/// Creates and disposes players back to back, like a user flicking between
/// channels. Shows how many swaps completed; a hang stops the counter.
class SwitchTest extends StatefulWidget {
  const SwitchTest({super.key});

  @override
  State<SwitchTest> createState() => _SwitchTestState();
}

class _SwitchTestState extends State<SwitchTest> {
  static const int total = 30;
  VideoPlayerController? _c;
  int _done = 0;
  String? _failure;
  bool _stopped = false;

  @override
  void initState() {
    super.initState();
    unawaited(_run());
  }

  // Back can arrive at any await; dispose() then disposes the current
  // controller, so every step re-checks _stopped.
  Future<void> _run() async {
    int i = 0;
    try {
      for (; i < total && !_stopped; i++) {
        final VideoPlayerController next = VideoPlayerController.networkUrl(
          Uri.parse(scenarios[i % 2].url),
        );
        final VideoPlayerController? previous = _c;
        setState(() => _c = next);
        await previous?.dispose();
        if (_stopped) return;
        bool timedOut = false;
        await next.initialize().timeout(
          const Duration(seconds: 15),
          onTimeout: () => timedOut = true,
        );
        if (_stopped) return;
        if (timedOut) {
          _fail('initialize timed out at swap ${i + 1}');
          return;
        }
        await next.play();
        await Future<void>.delayed(const Duration(milliseconds: 800));
        if (_stopped) return;
        setState(() => _done = i + 1);
        debugPrint('[switch] $_done/$total');
      }
    } catch (e) {
      if (!_stopped) _fail('swap ${i + 1} failed: $e');
    }
  }

  void _fail(String message) {
    debugPrint('[switch] $message');
    if (mounted) setState(() => _failure = message);
  }

  @override
  void dispose() {
    _stopped = true;
    _c?.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final VideoPlayerController? c = _c;
    return BackKeyHandler(
      autofocus: true,
      child: Scaffold(
        backgroundColor: Colors.transparent,
        body: Stack(
          children: <Widget>[
            if (c != null && c.value.isInitialized)
              Center(
                child: AspectRatio(
                  aspectRatio: c.value.aspectRatio,
                  child: VideoPlayer(c),
                ),
              ),
            Positioned(
              left: 48,
              top: 48,
              child: Text(
                'Swaps: $_done / $total${_failure == null ? '' : '\n$_failure'}',
                style: const TextStyle(fontSize: 32, color: Colors.white),
              ),
            ),
          ],
        ),
      ),
    );
  }
}
