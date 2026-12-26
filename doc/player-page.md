# A player page

A page to copy: it plays a URL, shows errors, and leaves on Back.

```dart
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:video_player/video_player.dart';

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
            const SingleActivator(LogicalKeyboardKey.escape,
                includeRepeats: false): () => Navigator.of(context).maybePop(),
            const SingleActivator(LogicalKeyboardKey.goBack,
                includeRepeats: false): () => Navigator.of(context).maybePop(),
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
```

Keep the `Scaffold` and any widget behind the video transparent, or the video plane is
hidden.

## What the stock controller does differently

- `value.size` is taken once, at `initialize()`. If the TV has not told the video's size
  by then, it is that of the largest quality in the stream. If the TV tells no size at
  all, it is 0 x 0 and `value.aspectRatio` is 1.0: choose your own then. The TV gets the
  real size when it is known.
- `value.buffered` is always empty: LG's player does not say what it has loaded.
- `initialize()` can fail, and so can a video that plays: see [Errors](errors.md).

## Remote keys and Back

Back reaches the app only when `appinfo.json` has `"disableBackHistoryAPI": true`. On the
native embedder it then arrives as `LogicalKeyboardKey.escape` (per LG's
`webos_navigation` README); in the web runtime it arrives as `LogicalKeyboardKey.goBack`.
Handle both on every screen, as the player above does.
[`astraplay`](https://pub.dev/packages/astraplay) handles them, and the other remote keys,
for a player screen.
