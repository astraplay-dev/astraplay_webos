import 'dart:async';

import 'package:flutter/scheduler.dart';
import 'package:flutter/widgets.dart';

import 'hole.dart';
import 'log.dart';
import 'platform.dart';

/// Shows the platform video plane through a transparent hole in the Flutter
/// surface, and keeps the plane aligned with this widget.
///
/// The plane is positioned by the compositor, a step behind Flutter's frames,
/// so while the widget moves it paints black and re-places the plane once the
/// position has been still for [settle].
class WebosVideoSurface extends StatefulWidget {
  /// Creates the surface for [playerId].
  const WebosVideoSurface({
    super.key,
    required this.platform,
    required this.playerId,
  });

  /// The backend that owns the player.
  final WebosVideoPlayerPlatform platform;

  /// The player to show.
  final int playerId;

  /// How long the position must stay unchanged before the plane is moved.
  static const Duration settle = Duration(milliseconds: 100);

  @override
  State<WebosVideoSurface> createState() => _WebosVideoSurfaceState();
}

class _WebosVideoSurfaceState extends State<WebosVideoSurface> {
  Rect? _placed;
  Rect? _pending;
  Timer? _timer;
  Timer? _retry;
  int _failures = 0;
  bool _moving = false;
  bool _committing = false;
  bool _disposed = false;

  @override
  void initState() {
    super.initState();
    widget.platform.surfaceRevision(widget.playerId).addListener(_invalidate);
    SchedulerBinding.instance.addPostFrameCallback(_afterFrame);
  }

  @override
  void didUpdateWidget(WebosVideoSurface old) {
    super.didUpdateWidget(old);
    if (old.playerId != widget.playerId || old.platform != widget.platform) {
      old.platform.surfaceRevision(old.playerId).removeListener(_invalidate);
      widget.platform.surfaceRevision(widget.playerId).addListener(_invalidate);
      _invalidate();
    }
  }

  @override
  void dispose() {
    _disposed = true;
    _timer?.cancel();
    _retry?.cancel();
    widget.platform
        .surfaceRevision(widget.playerId)
        .removeListener(_invalidate);
    super.dispose();
  }

  /// Size, window or pipeline changed: place the plane again.
  void _invalidate() {
    _placed = null;
    _pending = null;
    _timer?.cancel();
    _timer = null;
    _retry?.cancel();
    _retry = null;
    _failures = 0;
    if (mounted) setState(() {});
  }

  // The size may still be unknown here; placeSurface then uses LG's
  // srcRect-only fallback and the plane is placed again when it arrives.
  bool get _canShow =>
      widget.platform.hasWindow(widget.playerId) &&
      widget.platform.isInitialized(widget.playerId);

  // Runs after every frame Flutter draws anyway. Anything that moves this
  // widget produces a frame, so no extra frames are requested.
  void _afterFrame(Duration _) {
    if (_disposed) return;
    SchedulerBinding.instance.addPostFrameCallback(_afterFrame);
    final RenderObject? box = context.findRenderObject();
    if (!_canShow || box is! RenderBox || !box.hasSize) return;
    final Rect rect = box.localToGlobal(Offset.zero) & box.size;
    if (rect == _placed) {
      // Back where the plane already is, e.g. after a failed move: show it
      // again. While a move is in flight, its result decides instead.
      if (_moving && !_committing) {
        _timer?.cancel();
        _timer = null;
        _pending = null;
        setState(() => _moving = false);
      }
      return;
    }
    if (rect == _pending) return;
    if (_retry?.isActive ?? false) return; // backing off after a failure
    _pending = rect;
    _timer?.cancel();
    final bool first = _placed == null;
    if (!first && !_moving) setState(() => _moving = true);
    _timer = Timer(first ? Duration.zero : WebosVideoSurface.settle, _commit);
  }

  Future<void> _commit() async {
    final Rect? rect = _pending;
    if (rect == null || _disposed) return;
    _committing = true;
    try {
      await widget.platform.placeSurface(widget.playerId, rect);
    } catch (e) {
      _committing = false;
      if (_disposed || _pending != rect) return;
      logMessage(
        'astraplay_webos(${widget.playerId}): '
        'placing the video failed: $e',
      );
      // Forget the attempt so a frame after the backoff places it again.
      _pending = null;
      _failures++;
      _retry?.cancel();
      _retry = Timer(_backoff(_failures), () {
        if (!_disposed && mounted) setState(() {});
      });
      return;
    }
    _committing = false;
    if (_disposed || _pending != rect) return;
    _failures = 0;
    setState(() {
      _placed = rect;
      _pending = null;
      _moving = false;
    });
  }

  /// 250 ms after the first failure, doubling up to 4 s.
  static Duration _backoff(int failures) =>
      Duration(milliseconds: 250 << (failures - 1).clamp(0, 4));

  @override
  Widget build(BuildContext context) {
    final bool show = _canShow && _placed != null && !_moving;
    return ColoredBox(
      color: const Color(0xFF000000),
      child: show ? const Hole() : const SizedBox.expand(),
    );
  }
}
