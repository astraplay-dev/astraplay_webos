import 'dart:typed_data';

import 'package:flutter/foundation.dart' show internal;

/// DRM scheme of a source.
///
/// The order matches the native enum: 0 none, 1 PlayReady, 2 Widevine.
enum WebosDrmScheme {
  /// Clear content.
  none,

  /// Microsoft PlayReady.
  playReady,

  /// Google Widevine.
  widevine,
}

/// Returns licence bytes for a CDM [challenge].
///
/// Playback waits for the licence, but nothing else does. If this fails or
/// returns no bytes, or the platform refuses them, the player fails with error
/// -5.
typedef WebosLicenseCallback = Future<Uint8List> Function(Uint8List challenge);

/// DRM settings for one source. Give [licenseServerUrl] or [licenseCallback].
class WebosDrmConfig {
  /// Creates DRM settings.
  const WebosDrmConfig({
    required this.scheme,
    this.licenseServerUrl,
    this.licenseCallback,
  });

  /// The DRM scheme.
  final WebosDrmScheme scheme;

  /// Licence server the platform calls directly.
  final String? licenseServerUrl;

  /// App-side licence request, used instead of [licenseServerUrl].
  final WebosLicenseCallback? licenseCallback;

  /// The map the native player expects.
  @internal
  Map<String, Object?> toNativeMap() => <String, Object?>{
    'drmType': scheme.index,
    'licenseServerUrl': licenseServerUrl,
    'useLicenseCallback': licenseCallback != null,
  };
}
