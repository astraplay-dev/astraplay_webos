import 'dart:async';

import 'package:astraplay_webos/astraplay_webos.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'fakes.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();
  late List<String> log;
  late FakeNative native;
  late FakeWindows windows;
  late WebosVideoPlayerPlatform p;
  late List<Object> errors;
  late List<VideoEventType> events;

  setUp(() async {
    log = [];
    errors = [];
    events = [];
    native = FakeNative(log);
    windows = FakeWindows(log);
    p = WebosVideoPlayerPlatform.withHost(native, windows);
    await p.init();
  });

  Future<void> settle() => Future<void>.delayed(Duration.zero);

  void emit(int id, Map<String, Object?> event) =>
      native.eventsById[id]!.add(event);

  /// A player whose two renditions are known; [loaded] also finishes loading.
  Future<int> start({bool loaded = true, Size? maxVideoSize}) async {
    p.sources.set(
      'https://a/v.m3u8',
      WebosSourceOptions(maxVideoSize: maxVideoSize),
    );
    final int id = (await p.createWithOptions(
      VideoCreationOptions(
        dataSource: DataSource(
          sourceType: DataSourceType.network,
          uri: 'https://a/v.m3u8',
        ),
        viewType: VideoViewType.platformView,
      ),
    ))!;
    p
        .videoEventsFor(id)
        .listen(
          (e) => events.add(e.eventType),
          onError: (Object e) => errors.add(e),
        );
    emit(id, {
      'event': 'initialized',
      'duration': 1000,
      'width': 1920,
      'height': 1080,
      'audioTracks': [
        {'language': 'en'},
        {'language': 'ar'},
      ],
      'videoTracks': [
        {'width': 1920, 'height': 1080, 'bitrate': 6000000, 'codec': 'h264'},
        {'width': 1280, 'height': 720, 'frameRate': 25.0},
      ],
    });
    if (loaded) emit(id, {'event': 'onLoaded'});
    await settle();
    return id;
  }

  VideoTrack track(int i) => VideoTrack(id: '$i', isSelected: false);

  Future<List<bool>> selected(int id) async => [
    for (final t in await p.getVideoTracks(id)) t.isSelected,
  ];

  int count(String prefix) => log.where((l) => l.startsWith(prefix)).length;

  test('getVideoTracks lists the renditions, none selected at first', () async {
    final id = await start();
    expect(p.isVideoTrackSupportAvailable(), isTrue);
    expect(await p.getVideoTracks(id), const [
      VideoTrack(
        id: '0',
        isSelected: false,
        width: 1920,
        height: 1080,
        bitrate: 6000000,
        codec: 'h264',
      ),
      VideoTrack(
        id: '1',
        isSelected: false,
        width: 1280,
        height: 720,
        frameRate: 25,
      ),
    ]);
    expect(await p.getVideoTracks(99), isEmpty);
  });

  test('selecting a rendition reaches native and marks it selected', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    expect(log, contains('track:$id:video:1'));
    expect(await selected(id), [false, true]);
    expect(count('unload'), 0);
  });

  test('a bad id fails and changes nothing', () async {
    final id = await start();
    for (final bad in ['x', '2', '-1']) {
      await expectLater(
        p.selectVideoTrack(id, VideoTrack(id: bad, isSelected: false)),
        throwsArgumentError,
      );
    }
    expect(count('track:'), 0);
    expect(await selected(id), [false, false]);
  });

  test('a refused selection fails and is not marked selected', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(0));
    native.selectError = PlatformException(code: 'select_failed');
    await expectLater(
      p.selectVideoTrack(id, track(1)),
      throwsA(isA<PlatformException>()),
    );
    expect(await selected(id), [true, false]);
  });

  test('a selection made while loading is applied once loaded', () async {
    final id = await start(loaded: false);
    await p.selectVideoTrack(id, track(1));
    expect(count('track:'), 0);
    emit(id, {'event': 'onLoaded'});
    await settle();
    // onLoaded comes again after every rebuffer.
    emit(id, {'event': 'onLoaded'});
    await settle();
    expect(count('track:$id:video:1'), 1);
  });

  test('auto without a selection leaves the pipeline alone', () async {
    final id = await start();
    await p.selectVideoTrack(id, null);
    expect(count('unload'), 0);
    expect(count('reload'), 0);
  });

  test(
    'auto after a selection reloads, window destroyed after unload',
    () async {
      final id = await start();
      await p.selectVideoTrack(id, track(1));
      log.clear();
      native.unloadGate = Completer<void>();
      final done = p.selectVideoTrack(id, null);
      await settle();
      expect(log, ['unload:$id']);
      native.unloadGate!.complete();
      await done;
      expect(log, [
        'unload:$id',
        'unloaded:$id',
        'window.dispose:w1',
        'reload:$id:w2',
      ]);
      emit(id, {'event': 'onLoaded'});
      await settle();
      expect(count('track:'), 0);
      expect(await selected(id), [false, false]);
      expect(p.hasWindow(id), isTrue);
    },
  );

  test('auto while a selection is still in flight undoes it', () async {
    final id = await start();
    native.selectGate = Completer<void>();
    final first = p.selectVideoTrack(id, track(1));
    await settle();
    final auto = p.selectVideoTrack(id, null);
    native.selectGate!.complete();
    await Future.wait([first, auto]);
    expect(log, containsAllInOrder(['track:$id:video:1', 'reload:$id:w2']));
    expect(await selected(id), [false, false]);
  });

  test('auto twice reloads once', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    await Future.wait([
      p.selectVideoTrack(id, null),
      p.selectVideoTrack(id, null),
    ]);
    expect(count('reload:'), 1);
  });

  test('a selection made during the auto reload is applied after it', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    native.unloadGate = Completer<void>();
    final auto = p.selectVideoTrack(id, null);
    await settle();
    final second = p.selectVideoTrack(id, track(0));
    native.unloadGate!.complete();
    await Future.wait([auto, second]);
    expect(log, isNot(contains('track:$id:video:0')));
    emit(id, {'event': 'onLoaded'});
    await settle();
    expect(log, containsAllInOrder(['reload:$id:w2', 'track:$id:video:0']));
    expect(await selected(id), [true, false]);
  });

  test('dispose during the auto reload neither reloads nor stalls', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    native.unloadGate = Completer<void>();
    final auto = p.selectVideoTrack(id, null);
    await settle();
    await p.dispose(id);
    expect(log, isNot(contains('window.dispose:w1')));
    native.unloadGate!.complete();
    await auto.timeout(const Duration(seconds: 1));
    expect(
      log,
      containsAllInOrder(['native.disposed:$id', 'window.dispose:w1']),
    );
    expect(count('reload:'), 0);
    expect(count('window.dispose'), 1);
  });

  test('dispose while the auto reload makes a window destroys it', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    windows.createGate = Completer<void>();
    final auto = p.selectVideoTrack(id, null);
    await settle();
    await p.dispose(id);
    windows.createGate!.complete();
    await auto;
    expect(log, contains('window.dispose:w2'));
    expect(count('reload:'), 0);
  });

  test('hide during the auto reload ends unloaded, resume loads', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    native.unloadGate = Completer<void>();
    final auto = p.selectVideoTrack(id, null);
    await settle();
    native.lifecycle.add('hidden');
    await settle();
    native.unloadGate!.complete();
    await auto;
    await settle();
    expect(p.hasWindow(id), isFalse);
    expect(
      log,
      containsAllInOrder([
        'window.dispose:w1',
        'reload:$id:w2',
        'unload:$id',
        'window.dispose:w2',
      ]),
    );
    native.lifecycle.add('resumed');
    await settle();
    expect(log.last, 'reload:$id:w3');
  });

  test('a selection survives a hide and resume', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    native.lifecycle.add('hidden');
    await settle();
    native.lifecycle.add('resumed');
    await settle();
    expect(count('track:'), 1);
    emit(id, {'event': 'onLoaded'});
    await settle();
    expect(count('track:$id:video:1'), 2);
    expect(await selected(id), [false, true]);
  });

  test('auto chosen while hidden only drops the selection', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    native.lifecycle.add('hidden');
    await settle();
    await p.selectVideoTrack(id, null);
    expect(count('reload:'), 0);
    native.lifecycle.add('resumed');
    await settle();
    emit(id, {'event': 'onLoaded'});
    await settle();
    expect(count('reload:'), 1);
    expect(count('track:'), 1);
  });

  test('a selection refused after a reload is reported as lost', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    native.lifecycle.add('hidden');
    await settle();
    native.lifecycle.add('resumed');
    await settle();
    native.selectError = PlatformException(code: 'select_failed');
    emit(id, {'event': 'onLoaded'});
    await settle();
    expect(await selected(id), [false, false]);
  });

  Matcher failsReload() => throwsA(
    isA<PlatformException>().having((e) => e.code, 'code', 'reload_failed'),
  );

  test('a refused auto reload fails, and the player gets the error', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    native.reloadFails = true;
    await expectLater(p.selectVideoTrack(id, null), failsReload());
    await settle();
    expect(errors, hasLength(1));
    expect(events.last, VideoEventType.unknown);
    expect(events, contains(VideoEventType.bufferingEnd));
    // The window made for it is gone, and a resume makes no other.
    expect(p.hasWindow(id), isFalse);
    expect(count('window.dispose:w2'), 1);
    native.lifecycle
      ..add('hidden')
      ..add('resumed');
    await settle();
    await settle();
    expect(count('reload:'), 1);
    expect(p.hasWindow(id), isFalse);
  });

  test('auto that gets no window fails', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    windows.createReturnsNull = true;
    await expectLater(p.selectVideoTrack(id, null), failsReload());
    await settle();
    expect(errors, hasLength(1));
    expect(p.hasWindow(id), isFalse);
  });

  test(
    'auto whose window cannot be created fails and can be retried',
    () async {
      final id = await start();
      await p.selectVideoTrack(id, track(1));
      windows.createError = PlatformException(code: 'x');
      await expectLater(p.selectVideoTrack(id, null), failsReload());
      expect(count('reload:'), 0);
      await p.selectVideoTrack(id, null);
      expect(count('reload:'), 1);
      expect(p.hasWindow(id), isTrue);
    },
  );

  test('two queued autos both report the failure', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    native.reloadFails = true;
    await Future.wait([
      expectLater(p.selectVideoTrack(id, null), failsReload()),
      expectLater(p.selectVideoTrack(id, null), failsReload()),
    ]);
    expect(count('reload:'), 1);
  });

  test('with two queued selections the refused one fails', () async {
    final id = await start();
    native.selectError = PlatformException(code: 'select_failed');
    final first = p.selectVideoTrack(id, track(0));
    final second = p.selectVideoTrack(id, track(1));
    await first; // Superseded, never sent.
    await expectLater(second, throwsA(isA<PlatformException>()));
    expect(log.where((l) => l.startsWith('track:')), ['track:$id:video:1']);
    expect(await selected(id), [false, false]);
  });

  test('a selection refused in flight does not undo the next one', () async {
    final id = await start();
    native
      ..selectGate = Completer<void>()
      ..selectError = PlatformException(code: 'select_failed');
    final first = expectLater(
      p.selectVideoTrack(id, track(0)),
      throwsA(isA<PlatformException>()),
    );
    await settle();
    final second = p.selectVideoTrack(id, track(1));
    native.selectGate!.complete();
    await first;
    native.selectError = null;
    await second;
    expect(await selected(id), [false, true]);
  });

  test('a selection racing with a removed pipeline is kept', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(0));
    native
      ..selectGate = Completer<void>()
      ..selectError = PlatformException(code: 'select_failed');
    final racing = p.selectVideoTrack(id, track(1));
    await settle();
    emit(id, {'event': 'onUnloaded'});
    await settle();
    native.selectGate!.complete();
    await racing; // Not refused: there was no pipeline to refuse it.
    expect(await selected(id), [false, true]);

    // Refused by the new pipeline: the earlier selection comes back.
    native
      ..selectGate = null
      ..refusedVideo = 1
      ..selectError = null;
    emit(id, {'event': 'onLoaded'});
    await settle();
    expect(log.last, 'track:$id:video:0');
    expect(await selected(id), [true, false]);
  });

  test('auto overtaken by a refused selection keeps the old track', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(0));
    native.refusedVideo = 1;
    final auto = p.selectVideoTrack(id, null);
    final refused = expectLater(
      p.selectVideoTrack(id, track(1)),
      throwsA(isA<PlatformException>()),
    );
    await auto; // Overtaken: the pipeline is still on track 0.
    await refused;
    expect(count('unload'), 0);
    expect(await selected(id), [true, false]);

    // Auto still works afterwards.
    await p.selectVideoTrack(id, null);
    expect(count('reload:'), 1);
    expect(await selected(id), [false, false]);
  });

  test('auto chosen while hidden forgets the earlier selection', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(0));
    native.lifecycle.add('hidden');
    await settle();
    await p.selectVideoTrack(id, null);
    await p.selectVideoTrack(id, track(1));
    native.refusedVideo = 1;
    native.lifecycle.add('resumed');
    await settle();
    emit(id, {'event': 'onLoaded'});
    await settle();
    expect(count('track:$id:video:0'), 1);
    expect(await selected(id), [false, false]);
  });

  test('two players keep their own pipelines and selections', () async {
    final a = await start();
    final b = await start();
    await p.selectVideoTrack(a, track(0));
    await p.selectVideoTrack(b, track(1));
    await p.setPlaybackSpeed(b, 2);
    await p.selectVideoTrack(a, null);
    expect(count('unload:$b'), 0);
    emit(a, {'event': 'onLoaded'});
    await settle();
    native.lifecycle.add('hidden');
    await settle();
    native.lifecycle.add('resumed');
    await settle();
    log.clear();
    emit(a, {'event': 'onLoaded'});
    emit(b, {'event': 'onLoaded'});
    await settle();
    expect(log, ['speed:$b:2.0', 'track:$b:video:1']);
    expect(await selected(a), [false, false]);
    expect(await selected(b), [false, true]);
  });

  group('choices', () {
    Future<void> chooseAll(int id) async {
      await p.setPlaybackSpeed(id, 1.5);
      await p.selectAudioTrack(id, '1');
      await p.selectSubtitleTrack(id, 0);
      await p.setSubtitleEnabled(id, true);
      await p.setSubtitleSync(id, const Duration(milliseconds: 250));
    }

    List<String> sent(int id) => [
      'speed:$id:1.5',
      'track:$id:audio:1',
      'track:$id:text:0',
      'subs:$id:true',
      'sync:$id:250',
    ];

    test('are applied again after auto, and after hide and resume', () async {
      final id = await start();
      await chooseAll(id);
      expect(log, containsAllInOrder(sent(id)));
      await p.selectVideoTrack(id, track(1));

      await p.selectVideoTrack(id, null);
      log.clear();
      emit(id, {'event': 'onLoaded'});
      await settle();
      expect(log, sent(id));

      native.lifecycle.add('hidden');
      await settle();
      native.lifecycle.add('resumed');
      await settle();
      log.clear();
      emit(id, {'event': 'onLoaded'});
      await settle();
      // onLoaded comes again after every rebuffer.
      emit(id, {'event': 'onLoaded'});
      await settle();
      expect(log, sent(id));
    });

    test('made while loading are applied once loaded', () async {
      final id = await start(loaded: false);
      log.clear();
      await chooseAll(id);
      expect(log, isEmpty);
      emit(id, {'event': 'onLoaded'});
      await settle();
      expect(log, sent(id));
    });

    test('changed during a reload: only the last value is applied', () async {
      final id = await start();
      await chooseAll(id);
      await p.selectVideoTrack(id, track(1));
      await p.selectVideoTrack(id, null);
      log.clear();
      await p.setPlaybackSpeed(id, 2);
      expect(log, isEmpty);
      emit(id, {'event': 'onLoaded'});
      await settle();
      expect(log.where((l) => l.startsWith('speed')), ['speed:$id:2.0']);
    });

    test('first set during the replay is sent once', () async {
      final id = await start(loaded: false);
      await p.setPlaybackSpeed(id, 1.5);
      await p.selectAudioTrack(id, '0');
      native.selectGate = Completer<void>();
      log.clear();
      emit(id, {'event': 'onLoaded'});
      await settle();
      expect(log.last, 'track:$id:audio:0'); // The replay is here.
      final source = p.setSubtitleSource(id, Uri.parse('https://a/x.smi'));
      final audio = p.selectAudioTrack(id, '1');
      await settle();
      native.selectGate!.complete();
      await Future.wait([source, audio]);
      await settle();
      expect(count('source='), 1);
      expect(count('track:$id:audio:1'), 1);
      expect(count('track:$id:audio:0'), 1);
    });

    test('refused during the replay: the accepted one is sent', () async {
      final id = await start();
      await p.setPlaybackSpeed(id, 1.5);
      await p.setSubtitleSource(id, Uri.parse('https://a/old.smi'));
      native.lifecycle.add('hidden');
      await settle();
      native.lifecycle.add('resumed');
      await settle();
      await p.selectAudioTrack(id, '0');
      native
        ..selectGate = Completer<void>()
        ..subtitleGate = Completer<void>()
        ..refusedSubtitles.add('source=https://a/new.smi(null)');
      log.clear();
      emit(id, {'event': 'onLoaded'});
      await settle();
      final refused = expectLater(
        p.setSubtitleSource(id, Uri.parse('https://a/new.smi')),
        throwsA(isA<PlatformException>()),
      );
      await settle();
      // The replay reaches the file while the new one is still in flight.
      native.selectGate!.complete();
      await settle();
      native.subtitleGate!.complete();
      await refused;
      await settle();
      expect(log.where((l) => l.startsWith('source=')), [
        'source=https://a/new.smi(null):$id',
        'source=https://a/old.smi(null):$id',
      ]);
    });

    test('a refused audio track fails; a reload gets the accepted', () async {
      final id = await start();
      await p.selectAudioTrack(id, '0');
      native.selectError = PlatformException(code: 'select_failed');
      await expectLater(
        p.selectAudioTrack(id, '1'),
        throwsA(isA<PlatformException>()),
      );
      native.selectError = null;
      native.lifecycle.add('hidden');
      await settle();
      native.lifecycle.add('resumed');
      await settle();
      log.clear();
      emit(id, {'event': 'onLoaded'});
      await settle();
      expect(log, ['track:$id:audio:0']);
    });

    test('one that fails does not stop the others', () async {
      final id = await start(loaded: false);
      await chooseAll(id);
      native.selectError = PlatformException(code: 'x');
      emit(id, {'event': 'onLoaded'});
      await settle();
      expect(log, containsAllInOrder(sent(id)));
    });
  });

  test('a seek during the auto reload reaches native and completes', () async {
    final id = await start();
    await p.selectVideoTrack(id, track(1));
    await p.selectVideoTrack(id, null);
    await p.seekTo(id, Duration.zero).timeout(const Duration(seconds: 1));
    expect(log.last, 'seek:$id:0');
  });

  test('the maximum video size reaches native', () async {
    await start(maxVideoSize: const Size(1280, 720));
    expect(native.lastCreate!.maxVideoSize, const Size(1280, 720));
    await start();
    expect(native.lastCreate!.maxVideoSize, isNull);
  });

  test('currentRendition is the last videoInfo', () async {
    final id = await start();
    expect(p.currentRendition(id), isNull);
    emit(id, {'event': 'videoInfo', 'width': 1280, 'height': 720});
    await settle();
    final WebosVideoRendition current = p.currentRendition(id)!;
    expect(current.height, 720);
    expect(current.bitrate, isNull);
  });
}
