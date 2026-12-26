import 'package:flutter/services.dart';

/// The embedder's exported-window service: the surface a video plane is
/// bound to and positioned through.
abstract class WindowHost {
  /// Creates an exported window and returns its id.
  Future<String?> create();

  /// Destroys the window. Only call this after its pipeline is unloaded.
  Future<void> dispose(String windowId);

  /// Shows the [source]-sized video at [destination] in screen pixels. An
  /// empty [source] (size not yet known) sends LG's srcRect-only form.
  Future<void> resize(String windowId, Size source, Rect destination);
}

/// [WindowHost] over the flutter-webos embedder channel.
class MethodChannelWindowHost implements WindowHost {
  static const MethodChannel _channel = MethodChannel('webos/exported_windows');

  @override
  Future<String?> create() =>
      _channel.invokeMethod<String>('create', <String, Object?>{});

  @override
  Future<void> dispose(String windowId) => _channel.invokeMethod<void>(
    'dispose',
    <String, Object?>{'windowId': windowId},
  );

  @override
  Future<void> resize(String windowId, Size source, Rect destination) {
    final List<int> dst = <int>[
      destination.left.round(),
      destination.top.round(),
      destination.width.round(),
      destination.height.round(),
    ];
    // As LG's video_player_drm `viewRect` does when the size is 0x0.
    if (source.isEmpty) {
      return _channel.invokeMethod<void>('resize', <String, Object?>{
        'windowId': windowId,
        'srcRect': dst,
      });
    }
    return _channel.invokeMethod<void>('resize', <String, Object?>{
      'windowId': windowId,
      'srcRect': <int>[0, 0, source.width.round(), source.height.round()],
      'dstRect': dst,
    });
  }
}
