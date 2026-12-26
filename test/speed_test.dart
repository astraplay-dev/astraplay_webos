// What an app sees when the TV refuses a playback speed.
import 'dart:async';

import 'package:astraplay_webos/astraplay_webos.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player/video_player.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'fakes.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();
  late List<String> log;
  late FakeNative native;
  late VideoPlayerController c;

  Future<void> settle() async {
    for (int i = 0; i < 5; i++) {
      await Future<void>.delayed(Duration.zero);
    }
  }

  Future<void> emit(Map<String, Object?> event) async {
    native.eventsById[1]!.add(event);
    await settle();
  }

  List<String> speeds() => log.where((l) => l.startsWith('speed')).toList();

  /// The speeds a new pipeline gets.
  Future<List<String>> afterReload() async {
    native.lifecycle.add('hidden');
    await settle();
    native.lifecycle.add('resumed');
    await settle();
    log.clear();
    await emit({'event': 'onLoaded'});
    return speeds();
  }

  setUp(() async {
    log = [];
    native = FakeNative(log);
    VideoPlayerPlatform.instance = WebosVideoPlayerPlatform.withHost(
      native,
      FakeWindows(log),
    );
    c = VideoPlayerController.networkUrl(Uri.parse('https://a/v.m3u8'));
    final Future<void> done = c.initialize();
    while (native.eventsById[1]?.hasListener != true) {
      await settle();
    }
    await emit({'event': 'initialized', 'duration': 60000});
    await emit({'event': 'onLoaded'});
    await done;
    addTearDown(c.dispose);
  });

  final Matcher refused = throwsA(
    isA<PlatformException>().having((e) => e.code, 'code', 'speed_failed'),
  );

  test('a refused speed fails the call; the player and 1.5 stay', () async {
    await c.play();
    await c.setPlaybackSpeed(1.5);
    native.refusedSpeeds.add(2);
    await expectLater(c.setPlaybackSpeed(2), refused);
    expect(c.value.hasError, isFalse);
    expect(await afterReload(), ['speed:1:1.5']);
  });

  test('the stock controller keeps the refused speed and sends it on play; '
      'setting one that works ends that', () async {
    await c.play();
    native.refusedSpeeds.add(2);
    await expectLater(c.setPlaybackSpeed(2), refused);
    expect(c.value.playbackSpeed, 2);
    await c.pause();
    await expectLater(c.play(), refused);
    expect(c.value.isPlaying, isTrue);

    await c.setPlaybackSpeed(1);
    await c.pause();
    await c.play();
    expect(await afterReload(), ['speed:1:1.0']);
  });

  test('while paused the stock controller sends it only on play', () async {
    native.refusedSpeeds.add(2);
    log.clear();
    await c.setPlaybackSpeed(2);
    expect(speeds(), isEmpty);
    await expectLater(c.play(), refused);
  });

  test('refused after the call: a reload gets the one before', () async {
    await c.play();
    await c.setPlaybackSpeed(1.5);
    await c.setPlaybackSpeed(2);
    await emit({'event': 'speedRefused', 'refused': 2.0, 'speed': 1.5});
    expect(c.value.hasError, isFalse);
    expect(await afterReload(), ['speed:1:1.5']);
  });

  test(
    'refused while a newer one is on its way: the newer one stays',
    () async {
      await c.play();
      await c.setPlaybackSpeed(2);
      // Native sends its event before it answers the next call.
      native.speedGate = Completer<void>();
      final Future<void> newer = c.setPlaybackSpeed(1.5);
      await emit({'event': 'speedRefused', 'refused': 2.0, 'speed': 1.0});
      native.speedGate!.complete();
      await newer;
      native.speedGate = null;
      expect(await afterReload(), ['speed:1:1.5']);
    },
  );

  test('refused while a newer one is refused too: 1.0', () async {
    await c.play();
    await c.setPlaybackSpeed(2);
    native.refusedSpeeds.add(3);
    native.speedGate = Completer<void>();
    final newer = expectLater(c.setPlaybackSpeed(3), refused);
    await emit({'event': 'speedRefused', 'refused': 2.0, 'speed': 1.0});
    native.speedGate!.complete();
    await newer;
    native.speedGate = null;
    expect(await afterReload(), ['speed:1:1.0']);
  });

  test('refused after quick changes, native at 1.0: so is a reload', () async {
    await c.play();
    await c.setPlaybackSpeed(1.5);
    native.refusedSpeeds.add(2);
    await expectLater(c.setPlaybackSpeed(2), refused);
    await c.setPlaybackSpeed(1.25);
    await emit({'event': 'speedRefused', 'refused': 1.25, 'speed': 1.0});
    expect(c.value.hasError, isFalse);
    expect(await afterReload(), ['speed:1:1.0']);
  });

  test('refused after the call, then Home: the stock controller sends the '
      'refused one again, not the one before', () async {
    await c.play();
    await c.setPlaybackSpeed(1.5);
    await c.setPlaybackSpeed(2);
    await emit({'event': 'speedRefused', 'refused': 2.0, 'speed': 1.5});
    await c.pause(); // What it does when the app is hidden and comes back.
    await c.play();
    expect(await afterReload(), ['speed:1:2.0']);
  });
}
