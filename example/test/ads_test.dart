// The tests put a fake TV under the real backend, the real session and the real
// controls.
// ignore_for_file: invalid_use_of_internal_member
import 'dart:async';
import 'dart:math' as math;

import 'package:astraplay/astraplay.dart';
import 'package:astraplay_vast/astraplay_vast.dart';
// ignore: implementation_imports
import 'package:astraplay_webos/src/native_api.dart';
// ignore: implementation_imports
import 'package:astraplay_webos/src/platform.dart';
import 'package:astraplay_webos_example/ad_host.dart';
import 'package:astraplay_webos_example/ads_page.dart';
import 'package:astraplay_webos_example/ads_vmap.dart';
import 'package:astraplay_webos_example/main.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player/video_player.dart';
// Already resolved through video_player; needed for a fake backend.
// ignore: depend_on_referenced_packages
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import '../../test/fakes.dart';

const Duration _step = Duration(milliseconds: 100);

/// A TV whose players load at once and play in steps of [_step].
class _Tv extends FakeNative {
  _Tv() : super(<String>[]);

  /// How long each video is; any other URL never loads.
  final Map<String, Duration> lengths = <String, Duration>{
    contentUrl: const Duration(seconds: 90),
    longAdUrl: const Duration(seconds: 60),
    shortAdUrl: const Duration(seconds: 5),
  };

  /// URLs that fail to load.
  final Set<String> broken = <String>{};

  /// URLs that are live.
  final Set<String> live = <String>{};

  /// When set, a seek answers after it.
  Completer<void>? seekGate;

  final Map<int, CreateRequest> created = <int, CreateRequest>{};
  final Map<int, Duration> at = <int, Duration>{};
  final Set<int> playing = <int>{};

  /// The players that hold a pipeline, and the most there were at once.
  final Set<int> open = <int>{};
  int most = 0;

  /// The players made for [url], in order.
  List<int> of(String url) => <int>[
    for (final MapEntry<int, CreateRequest> e in created.entries)
      if (e.value.uri == url) e.key,
  ];

  bool isPlaying(String url) => of(url).any(playing.contains);

  @override
  Future<int> create(CreateRequest request) async {
    final int id = await super.create(request);
    // An async onCancel keeps cancel() inside the test's fake clock.
    eventsById[id] = StreamController<Object?>(onCancel: () async {});
    created[id] = request;
    at[id] = request.startPosition ?? Duration.zero;
    open.add(id);
    most = math.max(most, open.length);
    final String url = request.uri!;
    if (broken.contains(url)) {
      failNatively(id, '300', '300 network');
    } else if (live.contains(url)) {
      eventsById[id]!
        ..add(<String, Object?>{'event': 'initialized', 'live': true})
        ..add(<String, Object?>{'event': 'onLoaded'});
    } else if (lengths[url] case final Duration length) {
      eventsById[id]!
        ..add(<String, Object?>{
          'event': 'initialized',
          'duration': length.inMilliseconds,
          'live': false,
          'width': 1920,
          'height': 1080,
        })
        ..add(<String, Object?>{'event': 'onLoaded'});
    }
    return id;
  }

  @override
  Future<void> play(int id) async {
    await super.play(id);
    playing.add(id);
  }

  @override
  Future<void> pause(int id) async {
    await super.pause(id);
    playing.remove(id);
  }

  @override
  Future<void> seekTo(int id, Duration position) async {
    await seekGate?.future;
    await super.seekTo(id, position);
    at[id] = position;
  }

  @override
  Future<Duration> position(int id) async => at[id]!;

  @override
  Future<void> dispose(int id) async {
    playing.remove(id);
    await super.dispose(id);
    open.remove(id);
  }

  /// Lets every video play for [time].
  Future<void> run(WidgetTester t, Duration time) async {
    for (Duration d = Duration.zero; d < time; d += _step) {
      for (final int id in playing.toList()) {
        final Duration? length = lengths[created[id]!.uri];
        final Duration next = at[id]! + _step;
        at[id] = next;
        if (length != null && next >= length) {
          at[id] = length;
          playing.remove(id);
          eventsById[id]!.add(<String, Object?>{'event': 'completed'});
        }
      }
      await t.pump(_step);
    }
  }
}

const Duration _second = Duration(seconds: 1);

void main() {
  late _Tv tv;
  late List<String> lines;
  late DebugPrintCallback printBefore;

  /// A new TV. Call it inside the test, so that all its futures are on the fake
  /// clock.
  void useTv() {
    tv = _Tv();
    VideoPlayerPlatform.instance = WebosVideoPlayerPlatform.withHost(
      tv,
      FakeWindows(tv.log),
    );
  }

  Future<void> show(WidgetTester t) async {
    t.binding
      ..handleAppLifecycleStateChanged(AppLifecycleState.hidden)
      ..handleAppLifecycleStateChanged(AppLifecycleState.inactive)
      ..handleAppLifecycleStateChanged(AppLifecycleState.resumed);
    tv.lifecycle.add('resumed');
    await tv.run(t, _second);
  }

  /// Closes what a test opened without a page.
  final List<VoidCallback> closers = <VoidCallback>[];

  /// Runs after each test. Players that a failed test left open would still listen
  /// for Home, and make later tests fail too.
  Future<void> cleanUp(WidgetTester t) async {
    for (final Completer<void>? gate in <Completer<void>?>[
      tv.disposeGate,
      tv.seekGate,
    ]) {
      if (!(gate?.isCompleted ?? true)) gate!.complete();
    }
    await t.pumpWidget(const SizedBox());
    for (final VoidCallback close in closers) {
      try {
        close();
      } catch (_) {
        // The test had closed it already.
      }
    }
    final AppLifecycleState? state = t.binding.lifecycleState;
    if (state != null && state != AppLifecycleState.resumed) await show(t);
    await tv.run(t, const Duration(seconds: 10));
  }

  /// Runs [body] with the log in [lines].
  void adTest(String name, Future<void> Function(WidgetTester t) body) =>
      testWidgets(name, (WidgetTester t) async {
        useTv();
        lines = <String>[];
        printBefore = debugPrint;
        debugPrint = (String? line, {int? wrapWidth}) => lines.add('$line');
        closers.clear();
        bool hasPassed = false;
        try {
          await body(t);
          hasPassed = true;
        } finally {
          try {
            await cleanUp(t);
          } catch (_) {
            // Else this would hide why the test failed.
            if (hasPassed) rethrow;
          } finally {
            debugPrint = printBefore;
          }
        }
      });

  Future<void> openPage(
    WidgetTester t, {
    bool keep = false,
    Duration startAt = Duration.zero,
  }) async {
    await t.pumpWidget(
      MaterialApp(
        home: Builder(
          builder: (BuildContext context) => TextButton(
            autofocus: true,
            onPressed: () => Navigator.of(context).push(
              MaterialPageRoute<void>(
                builder: (_) => AdsPage(keepContent: keep, startAt: startAt),
              ),
            ),
            child: const Text('open'),
          ),
        ),
      ),
    );
    await t.pump();
    await t.sendKeyEvent(LogicalKeyboardKey.enter);
    await t.pump();
    await tv.run(t, _second);
  }

  Future<void> press(WidgetTester t, LogicalKeyboardKey key) async {
    await t.sendKeyEvent(key);
    await t.pump();
  }

  /// Checks that the page is gone and that no player is left.
  Future<void> expectClosed(WidgetTester t) async {
    await tv.run(t, _second);
    expect(find.byType(AdsPage), findsNothing);
    await tv.run(t, const Duration(seconds: 10));
    expect(tv.open, isEmpty);
    expect(t.takeException(), isNull);
  }

  Future<void> leave(WidgetTester t) async {
    await press(t, LogicalKeyboardKey.escape);
    // With its bar shown, the player's first Back hides the bar.
    if (find.byType(TvPlayerControls).evaluate().isNotEmpty) {
      await tv.run(t, _second);
      if (find.byType(AdsPage).evaluate().isNotEmpty) {
        await press(t, LogicalKeyboardKey.escape);
      }
    }
    await expectClosed(t);
  }

  Future<void> hide(WidgetTester t) async {
    t.binding
      ..handleAppLifecycleStateChanged(AppLifecycleState.inactive)
      ..handleAppLifecycleStateChanged(AppLifecycleState.hidden)
      ..handleAppLifecycleStateChanged(AppLifecycleState.paused);
    tv.lifecycle.add('hidden');
    await tv.run(t, _second);
  }

  TvAdControls bar(WidgetTester t) =>
      t.widget<TvAdControls>(find.byType(TvAdControls));
  TvPlaybackHandle handle(WidgetTester t) =>
      t.widget<TvPlayerControls>(find.byType(TvPlayerControls)).handle;

  /// Skips the first ad of the pre-roll and plays the second.
  Future<void> passPreRoll(WidgetTester t) async {
    await tv.run(t, const Duration(seconds: 7));
    await press(t, LogicalKeyboardKey.enter);
    await tv.run(t, const Duration(seconds: 7));
    expect(find.byType(TvPlayerControls), findsOneWidget);
    expect(tv.isPlaying(contentUrl), isTrue);
  }

  for (final bool keep in <bool>[false, true]) {
    group(keep ? 'keep' : 'release', () {
      final int allowed = keep ? 2 : 1;

      adTest('plays all breaks and closes the page', (WidgetTester t) async {
        await openPage(t, keep: keep);
        expect(bar(t).adNumber, 1);
        expect(bar(t).adCount, 2);
        expect(tv.isPlaying(longAdUrl), isTrue);
        expect(tv.of(contentUrl), isEmpty);

        await tv.run(t, const Duration(seconds: 61));
        expect(bar(t).adNumber, 2);
        expect(bar(t).skipIn, isNull);
        await tv.run(t, const Duration(seconds: 5));
        expect(tv.isPlaying(contentUrl), isTrue);

        // The mid-roll at 0:30.
        await tv.run(t, const Duration(seconds: 30));
        expect(tv.isPlaying(shortAdUrl), isTrue);
        expect(tv.isPlaying(contentUrl), isFalse);
        await tv.run(t, const Duration(seconds: 6));
        expect(tv.isPlaying(contentUrl), isTrue);
        if (keep) {
          expect(tv.of(contentUrl), hasLength(1));
        } else {
          final Duration start =
              tv.created[tv.of(contentUrl).last]!.startPosition!;
          expect(start.inSeconds, inInclusiveRange(29, 31));
        }

        // The dead ad at 1:00, after the host's own limit.
        await tv.run(t, const Duration(seconds: 30));
        expect(tv.of(deadAdUrl), hasLength(1));
        expect(tv.isPlaying(contentUrl), isFalse);
        await tv.run(t, const Duration(seconds: 6));
        expect(tv.isPlaying(contentUrl), isTrue);
        expect(tv.open, hasLength(1));

        // The post-roll.
        await tv.run(t, const Duration(seconds: 30));
        expect(bar(t).adCount, 1);
        await tv.run(t, const Duration(seconds: 6));
        await expectClosed(t);
        expect(tv.most, allowed);
        final String log = lines.join('\n');
        for (final String beacon in <String>[
          'break-start?id=pre',
          'impression?ad=long',
          'complete?ad=short',
          'error?ad=dead&code=402',
          'break-end?id=post',
        ]) {
          expect(log, contains('[ads] beacon https://ads.invalid/$beacon'));
        }
        expect(log, contains(' ms: ad 2 of 2'));
        expect(log, isNot(contains('pause?')));
      });

      adTest('skips with the remote, and a repeated skip is harmless', (
        WidgetTester t,
      ) async {
        await openPage(t, keep: keep);
        await press(t, LogicalKeyboardKey.enter); // Pause: not yet allowed.
        expect(bar(t).paused, isTrue);
        await tv.run(t, _second);
        await press(t, LogicalKeyboardKey.mediaPlay);
        expect(bar(t).paused, isFalse);
        await tv.run(t, const Duration(seconds: 7));
        final VoidCallback skip = bar(t).onSkip;
        await press(t, LogicalKeyboardKey.enter);
        skip();
        skip();
        await tv.run(t, _second);
        expect(bar(t).adNumber, 2);
        expect(tv.isPlaying(shortAdUrl), isTrue);
        skip(); // This one cannot be skipped.
        await tv.run(t, _second);
        expect(tv.isPlaying(shortAdUrl), isTrue);
        expect(lines.where((String l) => l.contains('skip?')), hasLength(1));

        // While the ad goes away, the bar still says which one it was.
        tv.disposeGate = Completer<void>();
        await tv.run(t, const Duration(seconds: 4));
        expect(bar(t).loading, isTrue);
        expect(bar(t).adNumber, 2);
        expect(bar(t).adCount, 2);
        tv.disposeGate!.complete();
        await tv.run(t, _second);
        await leave(t);
      });

      adTest('Back leaves nothing open in any phase', (WidgetTester t) async {
        Future<void> tryAt(Duration time, {String? never}) async {
          useTv();
          if (never != null) tv.lengths.remove(never);
          await openPage(t, keep: keep);
          await tv.run(t, time);
          await leave(t);
          expect(tv.most, lessThanOrEqualTo(allowed));
          await t.pumpWidget(const SizedBox());
        }

        await tryAt(Duration.zero, never: longAdUrl); // The first ad loads.
        await tryAt(const Duration(seconds: 2)); // The first ad plays.
        await tryAt(const Duration(seconds: 61), never: shortAdUrl);
        await tryAt(const Duration(seconds: 65), never: contentUrl);
        await tryAt(const Duration(seconds: 78)); // The content plays.
        await tryAt(const Duration(seconds: 97)); // The mid-roll.
        await tryAt(const Duration(seconds: 134)); // The dead ad loads.
        await tryAt(const Duration(seconds: 167)); // The post-roll.
      });

      adTest('Home during an ad drops the break, and the content is back on '
          'return', (WidgetTester t) async {
        await openPage(t, keep: keep);
        await passPreRoll(t);
        await tv.run(t, const Duration(seconds: 29));
        expect(tv.isPlaying(shortAdUrl), isTrue);
        await hide(t);
        expect(tv.playing, isEmpty);
        expect(tv.open, hasLength(keep ? 1 : 0));
        await tv.run(t, const Duration(seconds: 20));
        expect(tv.playing, isEmpty);
        await show(t);
        expect(find.byType(TvPlayerControls), findsOneWidget);
        expect(tv.isPlaying(contentUrl), isTrue);
        expect(tv.at[tv.playing.single]!.inSeconds, inInclusiveRange(29, 33));
        await leave(t);
      });

      adTest('Home while an ad loads, and while the content comes back', (
        WidgetTester t,
      ) async {
        tv.lengths.remove(longAdUrl);
        await openPage(t, keep: keep);
        await hide(t);
        expect(tv.open, isEmpty);
        // The content does not come up on the return.
        final Duration length = tv.lengths.remove(contentUrl)!;
        await show(t);
        expect(tv.of(contentUrl), hasLength(1));
        await hide(t);
        tv.lengths[contentUrl] = length;
        await show(t);
        expect(tv.isPlaying(contentUrl), isTrue);
        expect(tv.open, hasLength(1));
        expect(tv.most, lessThanOrEqualTo(allowed));
        await leave(t);
      });

      adTest('Home during the post-roll closes the page on return', (
        WidgetTester t,
      ) async {
        await openPage(t, keep: keep);
        await tv.run(t, const Duration(seconds: 167));
        expect(tv.isPlaying(shortAdUrl), isTrue);
        await hide(t);
        await show(t);
        await expectClosed(t);
      });

      adTest('Home without an ad leaves the content to video_player', (
        WidgetTester t,
      ) async {
        await openPage(t, keep: keep);
        await passPreRoll(t);
        await handle(t).pause();
        await hide(t);
        await show(t);
        expect(tv.of(contentUrl), hasLength(1));
        expect(tv.playing, isEmpty);
        await leave(t);
      });

      adTest('a seek past two breaks plays the last, from where it went', (
        WidgetTester t,
      ) async {
        await openPage(t, keep: keep);
        await passPreRoll(t);
        // The TV is slow to answer, so the break begins before the seek ends.
        tv.seekGate = Completer<void>();
        unawaited(handle(t).seekTo(const Duration(seconds: 80)));
        await t.pump();
        expect(tv.of(deadAdUrl), hasLength(1));
        tv.seekGate!.complete();
        await tv.run(t, const Duration(seconds: 7));
        expect(tv.isPlaying(contentUrl), isTrue);
        expect(tv.at[tv.playing.single]!.inSeconds, inInclusiveRange(80, 82));
        // The mid-roll at 0:30 was passed over.
        expect(tv.of(shortAdUrl), hasLength(1));
        await leave(t);
      });

      adTest('a seek to the end plays the passed break and the post-roll', (
        WidgetTester t,
      ) async {
        await openPage(t, keep: keep);
        await passPreRoll(t);
        final int contents = tv.of(contentUrl).length;
        unawaited(handle(t).seekTo(const Duration(seconds: 90)));
        await tv.run(t, const Duration(seconds: 7));
        expect(tv.isPlaying(contentUrl), isFalse);
        expect(tv.of(contentUrl), hasLength(contents));
        expect(tv.isPlaying(shortAdUrl), isTrue);
        await tv.run(t, const Duration(seconds: 6));
        await expectClosed(t);
      });

      adTest('resumes in the middle after the pre-roll and the last break', (
        WidgetTester t,
      ) async {
        await openPage(t, keep: keep, startAt: const Duration(seconds: 45));
        await tv.run(t, const Duration(seconds: 66));
        expect(tv.of(shortAdUrl), hasLength(2));
        await tv.run(t, const Duration(seconds: 6));
        expect(tv.isPlaying(contentUrl), isTrue);
        expect(
          tv.created[tv.of(contentUrl).single]!.startPosition,
          const Duration(seconds: 45),
        );
        await leave(t);
      });

      adTest('shows the error when the content cannot go on', (
        WidgetTester t,
      ) async {
        await openPage(t, keep: keep);
        await passPreRoll(t);
        await tv.run(t, const Duration(seconds: 29));
        expect(tv.isPlaying(shortAdUrl), isTrue);
        tv.broken.add(contentUrl);
        // The system takes the paused player.
        if (keep) tv.failNatively(tv.of(contentUrl).single, '601', '601 taken');
        await tv.run(t, const Duration(seconds: 6));
        expect(find.byType(TvPlayerControls), findsOneWidget);
        expect(find.textContaining('300 network'), findsOneWidget);
        await leave(t);
        expect(tv.most, lessThanOrEqualTo(allowed));
      });

      adTest('tries the content again on Play', (WidgetTester t) async {
        await openPage(t, keep: keep);
        await passPreRoll(t);
        tv.broken.add(contentUrl);
        tv.failNatively(tv.of(contentUrl).last, '300', '300 network');
        await tv.run(t, _second);
        expect(find.textContaining('300 network'), findsOneWidget);
        await press(t, LogicalKeyboardKey.mediaPlay); // It fails again.
        await tv.run(t, _second);
        expect(find.textContaining('300 network'), findsOneWidget);
        tv.broken.clear();
        await press(t, LogicalKeyboardKey.mediaPlay);
        await tv.run(t, _second);
        expect(find.textContaining('300 network'), findsNothing);
        expect(tv.isPlaying(contentUrl), isTrue);
        expect(tv.open, hasLength(1));
        expect(tv.most, 1);
        await leave(t);
      });

      adTest('a broken content is not tried twice after a pre-roll', (
        WidgetTester t,
      ) async {
        tv.broken.add(contentUrl);
        await openPage(t, keep: keep);
        await tv.run(t, const Duration(seconds: 7));
        await press(t, LogicalKeyboardKey.enter);
        await tv.run(t, const Duration(seconds: 7));
        expect(find.textContaining('300 network'), findsOneWidget);
        expect(tv.of(contentUrl), hasLength(1));
        await leave(t);
      });

      adTest('a skip of a paused ad does not say that the next is paused', (
        WidgetTester t,
      ) async {
        tv.lengths.remove(shortAdUrl);
        await openPage(t, keep: keep);
        await tv.run(t, const Duration(seconds: 7));
        await press(t, LogicalKeyboardKey.mediaPause);
        expect(bar(t).paused, isTrue);
        await press(t, LogicalKeyboardKey.enter);
        await tv.run(t, _second);
        expect(bar(t).adNumber, 2);
        expect(bar(t).loading, isTrue);
        expect(bar(t).paused, isFalse);
        await leave(t);
      });

      for (final (String who, bool isPaused) in <(String, bool)>[
        ('the player', false),
        ('the viewer', true),
        ('the viewer, but went on by itself,', false),
      ]) {
        adTest('after an ad that was paused by $who and failed, the next one '
            '${isPaused ? 'waits' : 'plays'}, and the bar says so', (
          WidgetTester t,
        ) async {
          final Duration length = tv.lengths.remove(shortAdUrl)!;
          await openPage(t, keep: keep);
          final int first = tv.of(longAdUrl).single;
          void report(bool playing) =>
              tv.eventsById[first]!.add(<String, Object?>{
                'event': 'isPlayingStateUpdate',
                'isPlaying': playing,
              });
          if (who == 'the player') {
            report(false);
          } else {
            await press(t, LogicalKeyboardKey.mediaPause);
          }
          await tv.run(t, _second);
          expect(bar(t).paused, isTrue);
          if (who.contains('went on')) {
            report(true);
            await tv.run(t, _second);
            expect(bar(t).paused, isFalse);
          }
          tv.failNatively(first, '300', '300 network');
          await tv.run(t, _second);
          expect(bar(t).loading, isTrue);
          expect(bar(t).adNumber, 2);
          expect(bar(t).paused, isPaused);

          tv.eventsById[tv.of(shortAdUrl).single]!
            ..add(<String, Object?>{
              'event': 'initialized',
              'duration': length.inMilliseconds,
            })
            ..add(<String, Object?>{'event': 'onLoaded'});
          await tv.run(t, _second);
          expect(bar(t).loading, isFalse);
          expect(bar(t).paused, isPaused);
          expect(tv.isPlaying(shortAdUrl), !isPaused);
          if (isPaused) {
            await press(t, LogicalKeyboardKey.mediaPlay);
            expect(bar(t).paused, isFalse);
            expect(tv.isPlaying(shortAdUrl), isTrue);
          }
          await leave(t);
        });
      }

      adTest('is black where there is no picture', (WidgetTester t) async {
        final Duration ad = tv.lengths.remove(shortAdUrl)!;
        Color? behind() => t
            .widget<Scaffold>(
              find.descendant(
                of: find.byType(AdsPage),
                matching: find.byType(Scaffold),
              ),
            )
            .backgroundColor;
        await openPage(t, keep: keep);
        expect(find.byType(VideoPlayer), findsOneWidget);
        expect(behind(), Colors.transparent);
        await tv.run(t, const Duration(seconds: 7));
        await press(t, LogicalKeyboardKey.enter);
        await tv.run(t, _second);
        expect(find.byType(VideoPlayer), findsNothing);
        expect(behind(), Colors.black);
        await tv.run(t, const Duration(seconds: 6));
        expect(tv.isPlaying(contentUrl), isTrue);
        expect(behind(), Colors.transparent);
        tv.lengths[shortAdUrl] = ad;
        tv.failNatively(tv.of(contentUrl).last, '300', '300 network');
        await tv.run(t, _second);
        expect(behind(), Colors.black);
        await leave(t);
      });

      adTest('a pause while an ad loads can be taken back', (
        WidgetTester t,
      ) async {
        final Duration length = tv.lengths.remove(longAdUrl)!;
        await openPage(t, keep: keep);
        expect(bar(t).loading, isTrue);
        await press(t, LogicalKeyboardKey.mediaPause);
        expect(bar(t).paused, isTrue);
        final int id = tv.of(longAdUrl).single;
        tv.lengths[longAdUrl] = length;
        tv.eventsById[id]!
          ..add(<String, Object?>{
            'event': 'initialized',
            'duration': length.inMilliseconds,
          })
          ..add(<String, Object?>{'event': 'onLoaded'});
        await tv.run(t, _second);
        expect(bar(t).paused, isTrue);
        expect(tv.playing, isEmpty);
        await press(t, LogicalKeyboardKey.mediaPlay);
        await tv.run(t, _second);
        expect(bar(t).paused, isFalse);
        expect(tv.isPlaying(longAdUrl), isTrue);
        await leave(t);
      });
    });
  }

  adTest('the list opens the page for each strategy', (WidgetTester t) async {
    for (final (String title, bool keep, Duration startAt)
        in <(String, bool, Duration)>[
          ('Video with ads (release the player)', false, Duration.zero),
          ('Video with ads (keep the player)', true, Duration.zero),
          ('Video with ads, from 0:45', false, const Duration(seconds: 45)),
        ]) {
      await t.pumpWidget(const ExampleApp());
      await t.pump();
      await t.scrollUntilVisible(find.text(title), 200);
      await t.tap(find.text(title));
      await tv.run(t, _second);
      final AdsPage page = t.widget<AdsPage>(find.byType(AdsPage));
      expect(page.keepContent, keep);
      expect(page.startAt, startAt);
      await leave(t);
      await t.pumpWidget(const SizedBox());
    }
  });

  group('VideoAdHost', () {
    late VideoAdHost host;
    final Uri content = Uri.parse(contentUrl);
    const VastMediaFile mp4 = VastMediaFile(url: longAdUrl, type: 'video/mp4');

    void newHost({Duration startAt = Duration.zero, bool keepContent = false}) {
      final VideoAdHost made = host = VideoAdHost(
        content,
        startAt: startAt,
        keepContent: keepContent,
      );
      closers.add(made.dispose);
    }

    /// A session for [host].
    AdSession newSession(String vmap) {
      final AdSession session = AdSession(
        host: host,
        breaks: parseVmap(vmap).breaks,
        ping: (_) {},
      );
      // Before the host, as on the page.
      closers.insert(0, () => unawaited(session.dispose()));
      return session;
    }

    /// The result of [future], or its error, or null if it is still open.
    List<Object?> result(Future<Object?> future) {
      final List<Object?> results = <Object?>[];
      future.then(results.add, onError: results.add);
      return results;
    }

    Future<void> done(WidgetTester t) async {
      host.dispose();
      await tv.run(t, const Duration(seconds: 10));
      expect(tv.open, isEmpty);
      expect(t.takeException(), isNull);
    }

    adTest('gives up a load in time, and disposes its player', (
      WidgetTester t,
    ) async {
      newHost();
      final List<Object?> load = result(host.loadAd(Uri.parse(deadAdUrl), mp4));
      await tv.run(t, const Duration(seconds: 5));
      expect(load, isEmpty);
      await tv.run(t, const Duration(seconds: 2));
      expect(load.single, isA<TimeoutException>());
      expect(tv.open, isEmpty);
      await done(t);
    });

    adTest('gives up in time when the player cannot even be released', (
      WidgetTester t,
    ) async {
      newHost();
      tv.createError = PlatformException(code: 'no_player');
      final List<Object?> failed = result(
        host.loadAd(Uri.parse(longAdUrl), mp4),
      );
      await tv.run(t, const Duration(seconds: 4));
      expect(failed.single, isA<PlatformException>());

      tv
        ..createError = null
        ..disposeGate = Completer<void>();
      final List<Object?> hangs = result(
        host.loadAd(Uri.parse(deadAdUrl), mp4),
      );
      // Under AdLimits.load, which is 10 s.
      await tv.run(t, const Duration(milliseconds: 9600));
      expect(hangs.single, isA<TimeoutException>());
      tv.disposeGate!.complete();
      await done(t);
    });

    adTest('the last of pauseContent and resumeContent wins', (
      WidgetTester t,
    ) async {
      for (final bool keep in <bool>[false, true]) {
        newHost(keepContent: keep);
        await host.resumeContent();
        await tv.run(t, _second);
        tv.disposeGate = Completer<void>();
        unawaited(host.pauseContent());
        unawaited(host.resumeContent());
        await tv.run(t, _second);
        tv.disposeGate!.complete();
        await tv.run(t, _second);
        expect(tv.playing, hasLength(1));
        expect(tv.open, hasLength(1));
        expect(tv.most, 1);

        unawaited(host.pauseContent());
        unawaited(host.resumeContent());
        unawaited(host.pauseContent());
        await tv.run(t, const Duration(seconds: 5));
        expect(tv.playing, isEmpty);
        await done(t);
      }
    });

    adTest('a speed that the TV refuses is no error of the content', (
      WidgetTester t,
    ) async {
      tv.refusedSpeeds.add(1.5);
      for (final bool keep in <bool>[false, true]) {
        newHost(keepContent: keep);
        // An app that sets the viewer's speed on each new player. The controller
        // then sends it with each play().
        host.addListener(() {
          final VideoPlayerController? c = host.content;
          if (c != null && c.value.playbackSpeed != 1.5) {
            c.setPlaybackSpeed(1.5).ignore();
          }
        });
        for (int i = 0; i < 2; i++) {
          final List<Object?> resume = result(host.resumeContent());
          await tv.run(t, _second);
          expect(resume, <Object?>[null]);
          expect(host.content!.value.playbackSpeed, 1.5);
          expect(host.error, isNull);
          expect(tv.playing, hasLength(1));
          expect(lines.removeLast(), contains('speed_failed'));
          await host.pauseContent();
        }
        await done(t);
      }
    });

    adTest('has one pipeline when the break ends during a load', (
      WidgetTester t,
    ) async {
      newHost();
      final String ads = <String>[
        for (int i = 1; i <= 4; i++)
          '<Ad id="$i" sequence="$i"><InLine><Creatives><Creative><Linear>'
              '<Duration>00:00:05</Duration><MediaFiles>'
              '<MediaFile type="video/mp4">$deadAdUrl</MediaFile>'
              '</MediaFiles></Linear></Creative></Creatives></InLine></Ad>',
      ].join();
      final AdSession session = newSession(
        '<vmap:VMAP xmlns:vmap="http://www.iab.net/videosuite/vmap">'
        '<vmap:AdBreak timeOffset="start" breakType="linear">'
        '<vmap:AdSource><vmap:VASTAdData><VAST version="4.2">$ads</VAST>'
        '</vmap:VASTAdData></vmap:AdSource></vmap:AdBreak></vmap:VMAP>',
      );
      unawaited(session.start());
      await tv.run(t, const Duration(seconds: 19));
      expect(tv.of(deadAdUrl), hasLength(4));
      await tv.run(t, const Duration(seconds: 3));
      expect(tv.isPlaying(contentUrl), isTrue);
      expect(tv.most, 1);
      unawaited(session.dispose());
      await done(t);
    });

    adTest('pauseContent waits for a player that is on its way out', (
      WidgetTester t,
    ) async {
      newHost();
      unawaited(host.resumeContent());
      await tv.run(t, _second);
      tv.disposeGate = Completer<void>();
      unawaited(host.pauseContent());
      final List<Object?> second = result(host.pauseContent());
      await tv.run(t, _second);
      expect(second, isEmpty);
      tv.disposeGate!.complete();
      await tv.run(t, _second);
      expect(second, hasLength(1));
      await done(t);
    });

    adTest('resumeContent twice plays one content', (WidgetTester t) async {
      newHost();
      unawaited(host.resumeContent());
      unawaited(host.resumeContent());
      await tv.run(t, _second);
      expect(tv.of(contentUrl), hasLength(1));
      await done(t);
    });

    adTest('keeps the position when it is paused before the first picture', (
      WidgetTester t,
    ) async {
      newHost(startAt: const Duration(seconds: 45));
      unawaited(host.resumeContent());
      while (!(host.content?.value.isInitialized ?? false)) {
        await t.pump();
      }
      unawaited(host.pauseContent());
      await t.pump();
      expect(host.position, const Duration(seconds: 45));
      await done(t);
    });

    adTest('says why when the content gets no player at all', (
      WidgetTester t,
    ) async {
      newHost();
      tv.createError = PlatformException(code: 'no_player');
      final List<Object?> resume = result(host.resumeContent());
      await tv.run(t, _second);
      expect(resume.single, isA<PlatformException>());
      expect(host.error, contains('no_player'));
      expect(host.isResuming, isFalse);

      // Another try gets a new player.
      tv.createError = null;
      unawaited(host.resumeContent());
      await tv.run(t, const Duration(seconds: 5));
      expect(host.error, isNull);
      expect(tv.playing, hasLength(1));
      await done(t);
    });

    adTest('live content goes back to the live edge', (WidgetTester t) async {
      tv.live.add(contentUrl);
      for (final bool keep in <bool>[false, true]) {
        newHost(keepContent: keep);
        unawaited(host.resumeContent());
        await tv.run(t, const Duration(seconds: 3));
        unawaited(host.pauseContent());
        await tv.run(t, _second);
        tv.log.clear();
        unawaited(host.resumeContent());
        await tv.run(t, _second);
        expect(tv.playing, hasLength(1));
        expect(host.duration, isNull);
        if (keep) {
          expect(tv.log, contains(startsWith('reload:')));
        } else {
          expect(tv.lastCreate!.startPosition, isNull);
        }
        expect(tv.log, isNot(contains(startsWith('seek:'))));
        await done(t);
      }
    });

    adTest('seeks to the old position where webOS options do not work', (
      WidgetTester t,
    ) async {
      WebosVideoPlayerPlatform.current = null;
      newHost(startAt: const Duration(seconds: 45));
      unawaited(host.resumeContent());
      await tv.run(t, _second);
      expect(tv.lastCreate!.startPosition, isNull);
      expect(tv.log, contains('seek:1:45000'));
      expect(host.position.inSeconds, inInclusiveRange(45, 46));
      await done(t);
    });

    adTest('a pause while the old position is looked for is kept', (
      WidgetTester t,
    ) async {
      WebosVideoPlayerPlatform.current = null;
      tv.seekGate = Completer<void>();
      newHost(startAt: const Duration(seconds: 45), keepContent: true);
      unawaited(host.resumeContent());
      await tv.run(t, _second);
      unawaited(host.pauseContent());
      tv.seekGate!.complete();
      await tv.run(t, _second);
      expect(tv.open, hasLength(1));
      expect(tv.playing, isEmpty);
      expect(host.position, const Duration(seconds: 45));
      await done(t);
    });

    adTest('buffering is not a pause, and a pause by the player is', (
      WidgetTester t,
    ) async {
      newHost();
      final AdSession session = newSession(adsVmap);
      unawaited(session.start());
      await tv.run(t, const Duration(seconds: 2));
      bool paused() => (session.state as AdPlaying).paused;
      // As Android says it: not playing while it waits for data.
      tv.eventsById[1]!
        ..add(<String, Object?>{'event': 'bufferingStart'})
        ..add(<String, Object?>{
          'event': 'isPlayingStateUpdate',
          'isPlaying': false,
        });
      await t.pump();
      expect(host.ad!.value.isBuffering, isTrue);
      expect(paused(), isFalse);
      tv.eventsById[1]!
        ..add(<String, Object?>{'event': 'bufferingEnd'})
        ..add(<String, Object?>{
          'event': 'isPlayingStateUpdate',
          'isPlaying': false,
        });
      await t.pump();
      expect(paused(), isTrue);
      unawaited(session.dispose());
      await done(t);
    });

    adTest('listens to no player after it is disposed', (WidgetTester t) async {
      newHost(keepContent: true);
      unawaited(host.resumeContent());
      await tv.run(t, _second);
      final VideoPlayerController player = host.content!;
      final AdPlayback ad = await host.loadAd(Uri.parse(longAdUrl), mp4);
      final VideoPlayerController adPlayer = host.ad!;
      host.dispose();
      unawaited(ad.dispose()); // Late, but harmless.
      // ignore: invalid_use_of_protected_member
      expect(player.hasListeners, isFalse);
      // ignore: invalid_use_of_protected_member
      expect(adPlayer.hasListeners, isFalse);
      await tv.run(t, const Duration(seconds: 5));
      expect(tv.open, isEmpty);
    });
  });
}
