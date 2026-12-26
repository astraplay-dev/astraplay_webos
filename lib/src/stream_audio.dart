// Adapted from lg-flutter-webos/plugins pull request #13 (BSD-3-Clause).
// See UPSTREAM.md.

import 'dart:async';

import 'package:flutter/services.dart' show PlatformException;

import 'log.dart';

/// One Luna call: returns the reply, or null if there was none.
typedef LunaCall =
    Future<Map<String, dynamic>?> Function(
      String uri,
      Map<String, dynamic> payload,
    );

/// Per-stream mute through the platform media server.
///
/// LG's NDL media library has no volume call, so only two states exist:
/// 0.0 (muted) and 1.0 (audible). The decoder keeps running while muted.
class StreamAudio {
  /// Creates the mute controller. [luna] is read on every use, so the app can
  /// install its bridge after the player is created.
  StreamAudio(this._luna);

  /// The media server method used to mute one pipeline.
  static const String muteUri = 'luna://com.webos.media/setAudioMute';

  final LunaCall? Function() _luna;
  final Map<int, String> _mediaIds = <int, String>{};
  final Map<int, bool> _wantMuted = <int, bool>{};
  final Map<int, bool> _isMuted = <int, bool>{};
  // One Luna call per player at a time, so a reply cannot overtake a newer
  // request (mute -> unmute must end audible).
  final Map<int, Future<void>> _queue = <int, Future<void>>{};

  /// Requests [volume] (0.0 or 1.0) for player [id].
  ///
  /// Applies at once when the pipeline id is known, otherwise as soon as
  /// [onMediaId] delivers it.
  Future<void> setVolume(int id, double volume) async {
    if (volume.isNaN || volume < 0 || volume > 1) {
      throw PlatformException(
        code: 'invalid',
        message: 'volume must be within 0.0..1.0, got $volume',
      );
    }
    if (volume > 0 && volume < 1) {
      throw PlatformException(
        code: 'unsupported',
        message:
            'webOS can only mute (0.0) or play at full volume (1.0) per '
            'stream, not $volume',
      );
    }
    final wantMuted = volume == 0;
    // VideoPlayerController sends 1.0 during initialize(); that must never fail.
    if (!wantMuted && !(_wantMuted[id] ?? false)) return;
    if (_luna() == null) {
      throw PlatformException(
        code: 'unsupported',
        message: 'Mute needs a Luna bridge: set WebosVideoPlayer.lunaCall.',
      );
    }
    _wantMuted[id] = wantMuted;
    await _sync(id);
  }

  /// The native player reports its pipeline id on every load. A new pipeline
  /// starts audible, so a requested mute is applied again.
  void onMediaId(int id, String mediaId) {
    if (_mediaIds[id] == mediaId) return;
    _mediaIds[id] = mediaId;
    _isMuted[id] = false;
    _sync(id).catchError((Object e) {
      logMessage('astraplay_webos($id): applying mute failed: $e');
    });
  }

  /// Drops all state for a disposed player.
  void forget(int id) {
    _mediaIds.remove(id);
    _wantMuted.remove(id);
    _isMuted.remove(id);
    _queue.remove(id);
  }

  /// Queues a sync behind any call still running for [id]. The queued sync
  /// reads the wanted state when it runs, not when it was queued.
  Future<void> _sync(int id) {
    final Future<void> previous = _queue[id] ?? Future<void>.value();
    final Future<void> next = previous
        .then((_) {}, onError: (Object _) {})
        .then((_) => _syncNow(id));
    _queue[id] = next;
    return next;
  }

  Future<void> _syncNow(int id) async {
    final mediaId = _mediaIds[id];
    final call = _luna();
    if (mediaId == null || call == null) return;
    final want = _wantMuted[id] ?? false;
    if ((_isMuted[id] ?? false) == want) return;
    final reply = await call(muteUri, <String, dynamic>{
      'mediaId': mediaId,
      'isMuteOn': want,
    });
    if (reply == null || reply['returnValue'] != true) {
      throw PlatformException(
        code: 'mute_failed',
        message:
            'setAudioMute($want) was refused for $mediaId: '
            '${reply?['errorText'] ?? 'no reply'}',
      );
    }
    // Ignore the result if the pipeline was replaced while the call ran.
    if (_mediaIds[id] == mediaId) _isMuted[id] = want;
  }
}
