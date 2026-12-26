import 'dart:async';

import 'package:astraplay_vast/astraplay_vast.dart';
import 'package:astraplay_webos/astraplay_webos.dart';
import 'package:flutter/foundation.dart';
import 'package:video_player/video_player.dart';

/// Plays a video and its ads with `video_player`, for an [AdSession].
///
/// Copy this file into your app. `ads_page.dart` shows how to use it: draw
/// [content] or [ad], listen to this object, and forward [position], [duration]
/// and [hasEnded] to the session.
final class VideoAdHost extends AdPlayerHost with ChangeNotifier {
  VideoAdHost(
    this.contentUrl, {
    Duration startAt = Duration.zero,
    this.keepContent = false,
    this.loadLimit = const Duration(seconds: 6),
  }) : _position = startAt;

  final Uri contentUrl;

  /// What happens to the content's player during a break.
  ///
  /// True: it is paused and kept, so the content is back quickly. The TV then
  /// has to hold two videos at once. False: it is disposed, and made again at the
  /// old position, so there is one video at a time.
  ///
  /// True needs two decoders at once. LG does not document whether a TV has
  /// them. It may refuse the second video (601, 602) or take the first one's
  /// decoder (600, which is not reported). Prefer false.
  final bool keepContent;

  /// How long an ad may load. Together with [_releaseLimit] it must stay under
  /// `AdLimits.load` (10 s): after that the session gives up the whole break,
  /// and plays no other ad until [loadAd] has ended.
  final Duration loadLimit;

  /// How long to wait for a player to go away. `dispose()` of a controller that
  /// could not create its player never completes. It must stay under
  /// `AdLimits.host` (5 s).
  static const Duration _releaseLimit = Duration(milliseconds: 3500);

  /// The player of the content: null before it begins, and during a break if it
  /// is not kept.
  VideoPlayerController? get content => _content;
  VideoPlayerController? _content;

  /// The player of the ad that is on the screen.
  VideoPlayerController? get ad => _ad;
  VideoPlayerController? _ad;

  /// Why the content cannot be played. Show it, or the screen stays black.
  String? get error => _error;
  String? _error;

  /// Where the content is, also while it has no player.
  Duration get position => _position;
  Duration _position;

  /// The length of the content; null while it is not known, or live.
  Duration? get duration => _content == null ? null : _lengthOf(_content!);

  /// Whether the content is at its end. [resumeContent] then plays nothing.
  bool get hasEnded => _hasEnded;
  bool _hasEnded = false;

  /// Whether the content is on its way back and does not play yet.
  bool get isResuming => _isResuming;
  bool _isResuming = false;

  /// Whether the content is stopped for a break, or has not begun.
  bool _isStopped = true;
  bool _isLive = false;
  int _openSeeks = 0;
  bool _isDisposed = false;

  /// The number of the last [pauseContent] or [resumeContent]. The last one
  /// wins: an earlier one that is still waiting sees another number and stops.
  int _call = 0;

  /// Completes when the players that were released are gone.
  Future<void> _released = Future<void>.value();

  /// The player of an open [loadAd], and what ends its wait.
  VideoPlayerController? _loading;
  Completer<Never>? _cancelLoad;

  // ---- What the session calls ---------------------------------------------

  @override
  Future<void> pauseContent() async {
    _call++;
    _isStopped = true;
    _isResuming = false;
    _stopLoading(); // Only when the page calls this, on Home.
    final VideoPlayerController? player = _content;
    if (player == null) return _released; // Such as before a pre-roll.
    // Not initialized: it still loads, or it has failed.
    if (player.value.isInitialized) {
      _isLive = WebosVideoPlayer.isLive(player); // Always false elsewhere.
      if (keepContent) return player.pause();
    }
    await _releaseContent();
  }

  /// Plays the content, for the first time too, and again after an [error]. Else
  /// it does nothing if the content was not stopped.
  @override
  Future<void> resumeContent() async {
    if (_isDisposed || !_isStopped && _error == null) return;
    final int call = ++_call;
    // Also a kept player: the TV can take the decoder of a paused one away.
    if (_error != null) unawaited(_releaseContent());
    _isStopped = false;
    _isResuming = !_hasEnded;
    _error = null;
    _stopLoading();
    notifyListeners();
    if (_hasEnded) return;
    try {
      await _playContent(call);
    } catch (error) {
      if (call == _call) _error ??= '$error';
      rethrow;
    } finally {
      if (call == _call) {
        _isResuming = false;
        notifyListeners();
      }
    }
  }

  Future<void> _playContent(int call) async {
    VideoPlayerController? player = _content;
    if (player == null) {
      await _released;
      if (call != _call) return;
      // A live stream has no old position: a new player starts at the live edge.
      // Only webOS says that a stream is live. Elsewhere your app has to know.
      final Duration at = _isLive ? Duration.zero : _position;
      WebosVideoPlayer.configureSource(
        '$contentUrl',
        // Your DRM and other options go here too: each player needs them again.
        WebosSourceOptions(startPosition: at > Duration.zero ? at : null),
      );
      player = _content = VideoPlayerController.networkUrl(contentUrl)
        ..addListener(_onContent);
      notifyListeners();
      // No limit of its own: the viewer can press Back.
      await player.initialize();
      if (!WebosVideoPlayer.isActive && at > Duration.zero) {
        await player.seekTo(at);
      }
      // A new player has the default sound, tracks, subtitles and speed. If the
      // viewer can choose them, set them again here.
    } else if (_isLive) {
      await WebosVideoPlayer.seekToLiveEdge(player);
    }
    if (call != _call) return;
    // If the viewer pressed Pause while the content came back, this overrides it.
    try {
      await player.play();
    } catch (error) {
      // The controller sends its speed with play(). When the TV refuses only
      // that, the video plays all the same.
      if (player.value.hasError) rethrow;
      debugPrint('[ads] play() failed, but the player has no error: $error');
    }
  }

  @override
  Future<AdPlayback> loadAd(Uri url, VastMediaFile file) async {
    final bool isHls = file.type?.toLowerCase().contains('mpegurl') ?? false;
    final VideoPlayerController player = VideoPlayerController.networkUrl(
      url,
      // The URL of an ad often does not end in .m3u8.
      formatHint: isHls ? VideoFormat.hls : null,
    );
    final Completer<Never> cancel = _cancelLoad = Completer<Never>();
    _loading = player;
    try {
      await Future.any(<Future<void>>[
        player.initialize(),
        cancel.future,
      ]).timeout(loadLimit);
      if (_loading != player) throw StateError('The break is over');
    } catch (_) {
      // Else _stopLoading is releasing it.
      if (_loading == player) {
        _loading = null;
        await _release(player);
      }
      await _released;
      rethrow;
    }
    _loading = null;
    _ad = player;
    notifyListeners();
    return _VideoAd(this, player);
  }

  // ---- What the page calls ------------------------------------------------

  /// Moves the content. Send the viewer's seeks through here, not to the player:
  /// a break can begin before the player has moved, and the content must then go
  /// on at [to].
  Future<void> seekContent(Duration to) async {
    final Duration? length = duration;
    if (length == null) return;
    _position = to;
    _hasEnded = to >= length;
    _openSeeks++;
    try {
      await _content!.seekTo(to);
    } finally {
      _openSeeks--;
    }
  }

  /// Dispose the session first: it disposes the ad.
  @override
  void dispose() {
    _call++;
    _isDisposed = true;
    _stopLoading();
    unawaited(_releaseContent());
    super.dispose();
  }

  // ---- Inside -------------------------------------------------------------

  void _onContent() {
    final VideoPlayerValue value = _content!.value;
    if (value.hasError) {
      _error = value.errorDescription;
    } else if (value.isInitialized && _openSeeks == 0) {
      _hasEnded = value.isCompleted;
      // A new player says zero until it plays.
      if (!_hasEnded && value.position > Duration.zero) {
        _position = value.position;
      }
    }
    notifyListeners();
  }

  /// Releases the ad that is loading at once, so that the content waits for it.
  void _stopLoading() {
    final VideoPlayerController? player = _loading;
    if (player == null) return;
    _loading = null;
    _cancelLoad!.completeError(StateError('The break is over'));
    unawaited(_release(player));
  }

  Future<void> _releaseContent() async {
    final VideoPlayerController? player = _content;
    if (player == null) return;
    player.removeListener(_onContent);
    _content = null;
    notifyListeners(); // The page takes it off the screen.
    await _release(player);
  }

  /// Disposes [player]. It never fails, and ends in [_releaseLimit].
  Future<void> _release(VideoPlayerController player) {
    final Future<void> gone = Future.wait(<Future<void>>[
      _released,
      player.dispose(),
    ]);
    return _released = gone
        .timeout(_releaseLimit)
        .then<void>((_) {})
        .catchError((Object error) {
          debugPrint('[ads] a player was not released: $error');
        });
  }

  void _removeAd(VideoPlayerController player) {
    if (_ad != player) return;
    _ad = null;
    notifyListeners();
  }

  /// A late answer can come after [dispose].
  @override
  void notifyListeners() {
    if (!_isDisposed) super.notifyListeners();
  }
}

/// One ad, which tells the session what its player does.
final class _VideoAd extends AdPlayback {
  _VideoAd(this._host, this._player) {
    _player.addListener(_onChange);
  }

  final VideoAdHost _host;
  final VideoPlayerController _player;

  void _onChange() {
    final VideoPlayerValue value = _player.value;
    if (value.hasError) return reportError(value.errorDescription!);
    if (value.isCompleted) return reportEnded();
    // Some platforms say "not playing" while they wait for data. That is not a
    // pause.
    if (value.isPlaying || !value.isBuffering) reportPlaying(value.isPlaying);
    reportPosition(value.position);
  }

  @override
  Duration? get duration => _lengthOf(_player);

  @override
  Future<void> play() => _player.play();

  @override
  Future<void> pause() => _player.pause();

  @override
  Future<void> dispose() {
    _player.removeListener(_onChange);
    _host._removeAd(_player);
    return _host._release(_player);
  }
}

/// On webOS a live stream, or one of unknown length, has a stand-in of 100
/// years.
Duration? _lengthOf(VideoPlayerController player) {
  final Duration length = player.value.duration;
  final bool isKnown =
      length > Duration.zero && length != WebosVideoPlayer.liveDuration;
  return isKnown ? length : null;
}
