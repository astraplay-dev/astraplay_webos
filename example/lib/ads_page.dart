import 'dart:async';

import 'package:astraplay/astraplay.dart';
import 'package:astraplay_vast/astraplay_vast.dart';
import 'package:flutter/material.dart';
import 'package:video_player/video_player.dart';

import 'ad_host.dart';
import 'ads_vmap.dart';

/// "Big Buck Bunny" by the Blender Foundation (CC BY 3.0), on Mux's test server.
/// It answered on 2026-12-23.
const String contentUrl = 'https://test-streams.mux.dev/x36xhzz/x36xhzz.m3u8';

/// A video with ad breaks. It joins three packages: `astraplay_webos` plays,
/// `astraplay_vast` decides which ad plays when, and `astraplay` draws
/// the controls.
class AdsPage extends StatefulWidget {
  const AdsPage({
    super.key,
    this.keepContent = false,
    this.startAt = Duration.zero,
  });

  /// See [VideoAdHost.keepContent].
  final bool keepContent;

  /// Where the content begins, as if the viewer had watched a part before.
  final Duration startAt;

  @override
  State<AdsPage> createState() => _AdsPageState();
}

class _AdsPageState extends State<AdsPage> {
  late final VideoAdHost _host;

  late final AdSession _session;
  late final _ContentHandle _handle;
  late final StreamSubscription<AdState> _states;
  late final AppLifecycleListener _lifecycle;

  /// Keeps the video's widget when the controls around it are swapped.
  final GlobalKey _videoKey = GlobalKey();

  /// Which ad it is. `AdLoading` does not always say, and the last one then
  /// stays on the screen.
  int _number = 1;
  int _count = 1;

  /// Whether the break is paused. `AdLoading` does not say, but the viewer can
  /// pause then too, and must be able to go on.
  bool _isPaused = false;

  /// Whether the viewer asked for that pause, and not the player by itself. The
  /// next ad then waits too, if this one fails.
  bool _isPausedByViewer = false;

  /// Whether the last state had an ad that was paused.
  bool _adWasPaused = false;

  /// For the times in the log.
  final Stopwatch _clock = Stopwatch()..start();
  String _shown = '';

  bool _isEnding = false;
  bool _resumeOnShow = false;

  @override
  void initState() {
    super.initState();
    _host = VideoAdHost(
      Uri.parse(contentUrl),
      startAt: widget.startAt,
      keepContent: widget.keepContent,
    )..addListener(_onHost);
    _session = AdSession(
      host: _host,
      breaks: parseVmap(adsVmap).breaks,
      selectFile: (List<VastMediaFile> files) =>
          selectMediaFile(files, maxWidth: 1920, maxHeight: 1080),
      // Only for this example. Without it the beacons are really sent.
      ping: (Uri url) => debugPrint('[ads] beacon $url'),
      onError: (Object error, _) => debugPrint('[ads] error: $error'),
    );
    _states = _session.states.listen(_onState);
    _handle = _ContentHandle(_host, _session);
    _lifecycle = AppLifecycleListener(onHide: _onHide, onShow: _onShow);
    unawaited(_start());
  }

  Future<void> _start() async {
    // False: the viewer left the app or the page meanwhile.
    final bool mayStart = await _session.start(at: widget.startAt);
    // With an error, the session has tried already.
    if (mayStart && _host.error == null) _resume();
  }

  /// If an ad was played, the session has already called it. Twice is harmless.
  void _resume() => _host.resumeContent().ignore(); // The host keeps the error.

  /// Tells the session what the content does.
  void _onHost() {
    setState(() {});
    if (_session.state is! NoAd) return;
    if (_host.hasEnded) {
      unawaited(_end());
    } else if (_host.duration case final Duration duration) {
      // Live content has no length, so it gets no mid-rolls here. If you need
      // them, report your own position for it.
      _session
        ..contentDuration = duration
        ..contentPosition(_host.position);
    }
  }

  Future<void> _end() async {
    if (_isEnding) return;
    _isEnding = true;
    final bool isOver = await _session.contentEnded(); // Plays the post-roll.
    if (!mounted) return;
    // Not over: a break was still to play, or the viewer left the app. The host
    // says once more that the content has ended when it is resumed.
    _isEnding = false;
    if (isOver) unawaited(Navigator.of(context).maybePop());
  }

  void _onState(AdState state) => setState(() {
    final String shown = switch (state) {
      NoAd() => 'content',
      AdLoading() => 'loading',
      AdPlaying(:final int number, :final int count) => 'ad $number of $count',
    };
    if (shown != _shown) {
      debugPrint('[ads] ${_clock.elapsedMilliseconds} ms: $shown');
    }
    _shown = shown;
    switch (state) {
      case NoAd():
        _number = _count = 1;
        _isPaused = _isPausedByViewer = _adWasPaused = false;
      case AdLoading(:final int? number, :final int? count):
        _number = number ?? _number;
        _count = count ?? _count;
        _isPaused = _isPausedByViewer;
        _adWasPaused = false;
      case AdPlaying(:final int number, :final int count, :final bool paused):
        _number = number;
        _count = count;
        _isPaused = paused;
        // The ad went on, also if the player did that by itself.
        if (_adWasPaused && !paused) _isPausedByViewer = false;
        _adWasPaused = paused;
    }
  });

  void _pauseAd(bool pause) {
    setState(() => _isPaused = _isPausedByViewer = pause);
    pause ? _session.pause() : _session.resume();
  }

  /// It can come again when the ad has gone. The next one then cannot be skipped
  /// yet, or is loading, and stays as it is.
  void _skipAd() {
    final AdState state = _session.state;
    if (state is! AdPlaying || !state.canSkip) return;
    setState(() => _isPaused = _isPausedByViewer = false); // The next ad plays.
    _session.skip();
  }

  /// Home. The break is dropped: a TV may not keep the ad's video in the
  /// background. Without a break, `video_player` pauses the content and plays it
  /// again by itself.
  void _onHide() {
    _resumeOnShow = _session.state is! NoAd || _host.isResuming;
    unawaited(_session.abandonBreak());
    if (_resumeOnShow) _host.pauseContent().ignore();
  }

  void _onShow() {
    if (_resumeOnShow) _resume();
    _resumeOnShow = false;
  }

  @override
  void dispose() {
    _lifecycle.dispose();
    unawaited(_states.cancel());
    _host.removeListener(_onHost);
    unawaited(_session.dispose()); // First: it disposes the ad.
    _host.dispose();
    super.dispose();
  }

  void _back() => unawaited(Navigator.of(context).maybePop());

  @override
  Widget build(BuildContext context) {
    final AdState state = _session.state;
    final bool isAd = state is! NoAd;
    final VideoPlayerController? player = isAd ? _host.ad : _host.content;
    final String? error = isAd ? null : _host.error;
    final bool hasPicture =
        error == null && (player?.value.isInitialized ?? false);
    final Widget video = KeyedSubtree(
      key: _videoKey,
      child: Center(
        child: hasPicture
            ? AspectRatio(
                aspectRatio: player!.value.aspectRatio,
                child: VideoPlayer(player),
              )
            : error != null
            ? Text(
                'Cannot play this video. Press Play to try again.\n$error',
                style: const TextStyle(fontSize: 28),
              )
            // The ad controls say themselves that an ad loads.
            : isAd
            ? null
            : const CircularProgressIndicator(),
      ),
    );
    return Scaffold(
      // The TV draws the video behind the app. Without a video, what is behind
      // the app would show, such as the last player's window.
      backgroundColor: hasPicture ? Colors.transparent : Colors.black,
      // One of the two, in the same place, so that focus moves along. There is
      // no key for each ad: a double press on "Skip ad" would skip two.
      body: isAd
          ? _adControls(state, video)
          : TvPlayerControls(handle: _handle, onBack: _back, child: video),
    );
  }

  Widget _adControls(AdState state, Widget video) {
    final AdPlaying? ad = state is AdPlaying ? state : null;
    return TvAdControls(
      adNumber: _number,
      adCount: _count,
      position: ad?.position ?? Duration.zero,
      duration: ad?.duration,
      skipIn: ad?.skipRemaining,
      paused: _isPaused,
      loading: ad == null || (_host.ad?.value.isBuffering ?? false),
      onSkip: _skipAd,
      onPlay: () => _pauseAd(false),
      onPause: () => _pauseAd(true),
      // These ads have no page. If yours do and the TV can open it, pass
      // onLearnMore when ad?.clickThroughUrl is not null, and call
      // _session.click() in it.
      onBack: _back,
      child: video,
    );
  }
}

/// The content for `TvPlayerControls`. It stays the same while the player behind
/// it is released and made again, and it tells the session about seeks.
final class _ContentHandle extends TvPlaybackHandle {
  _ContentHandle(this._host, this._session);

  final VideoAdHost _host;
  final AdSession _session;

  @override
  bool get isPlaying => _host.content?.value.isPlaying ?? false;

  // Zero means unknown or live to the controls.
  @override
  Duration get duration => _host.duration ?? Duration.zero;

  @override
  Duration get position => _host.position;

  @override
  Future<void> play() async {
    if (_host.error != null) return _host.resumeContent(); // Try again.
    await _host.content?.play();
  }

  @override
  Future<void> pause() async => _host.content?.pause();

  @override
  Future<void> seekTo(Duration position) async {
    if (_host.duration == null) return; // Still loading, or live.
    _session.contentSeek(_host.position, position);
    await _host.seekContent(position);
  }

  @override
  void addListener(VoidCallback listener) => _host.addListener(listener);

  @override
  void removeListener(VoidCallback listener) => _host.removeListener(listener);
}
