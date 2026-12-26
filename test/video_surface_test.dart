import 'package:astraplay_webos/src/hole.dart';
import 'package:astraplay_webos/src/platform.dart';
import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:video_player_platform_interface/video_player_platform_interface.dart';

import 'fakes.dart';

void main() {
  late List<String> log;
  late FakeNative native;
  late FakeWindows windows;
  late WebosVideoPlayerPlatform p;
  late int id;

  Future<void> setUpPlayer() async {
    log = [];
    native = FakeNative(log);
    windows = FakeWindows(log);
    p = WebosVideoPlayerPlatform.withHost(native, windows);
    await p.init();
    id = (await p.createWithOptions(
      VideoCreationOptions(
        dataSource: DataSource(
          sourceType: DataSourceType.network,
          uri: 'https://a/v.mp4',
        ),
        viewType: VideoViewType.platformView,
      ),
    ))!;
    p.videoEventsFor(id).listen((_) {});
  }

  Widget at(Offset offset) => Directionality(
    textDirection: TextDirection.ltr,
    child: Stack(
      children: [
        Positioned(
          left: offset.dx,
          top: offset.dy,
          width: 640,
          height: 360,
          child: p.buildViewWithOptions(VideoViewOptions(playerId: id)),
        ),
      ],
    ),
  );

  void initialized() => native.eventsById[id]!.add({
    'event': 'initialized',
    'duration': 1,
    'width': 1920,
    'height': 1080,
  });

  testWidgets(
    'black until initialized, then a hole placed at the widget rect',
    (tester) async {
      await tester.runAsync(setUpPlayer);
      await tester.pumpWidget(at(Offset.zero));
      expect(find.byType(Hole), findsNothing);
      expect(log.where((l) => l.startsWith('resize')), isEmpty);

      await tester.runAsync(() async => initialized());
      await tester.pump();
      await tester.pump(const Duration(milliseconds: 150));
      expect(find.byType(Hole), findsOneWidget);
      expect(log, contains('resize:w1:1920x1080->0,0,640x360'));
    },
  );

  testWidgets(
    'size unknown at initialized: hole placed with LG\'s fallback, then '
    'placed again when the size arrives',
    (tester) async {
      await tester.runAsync(setUpPlayer);
      await tester.pumpWidget(at(Offset.zero));
      await tester.runAsync(
        () async => native.eventsById[id]!.add({
          'event': 'initialized',
          'duration': 1,
          'width': 0,
          'height': 0,
        }),
      );
      await tester.pump();
      await tester.pump(const Duration(milliseconds: 150));
      expect(find.byType(Hole), findsOneWidget);
      expect(log, contains('resize:w1:0x0->0,0,640x360'));

      await tester.runAsync(
        () async => native.eventsById[id]!.add({
          'event': 'videoSize',
          'width': 1920,
          'height': 1080,
        }),
      );
      await tester.pump();
      await tester.pump(const Duration(milliseconds: 150));
      expect(find.byType(Hole), findsOneWidget);
      expect(log, contains('resize:w1:1920x1080->0,0,640x360'));
    },
  );

  testWidgets('moving hides the hole, then re-places once settled', (
    tester,
  ) async {
    await tester.runAsync(setUpPlayer);
    await tester.pumpWidget(at(Offset.zero));
    await tester.runAsync(() async => initialized());
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 150));

    await tester.pumpWidget(at(const Offset(100, 50)));
    await tester.pump();
    expect(find.byType(Hole), findsNothing);
    await tester.pump(const Duration(milliseconds: 150));
    await tester.pump();
    expect(find.byType(Hole), findsOneWidget);
    expect(log, contains('resize:w1:1920x1080->100,50,640x360'));
  });

  testWidgets('a failed placement is retried after a pause', (tester) async {
    await tester.runAsync(setUpPlayer);
    windows.resizeError = PlatformException(code: 'x');
    await tester.pumpWidget(at(Offset.zero));
    await tester.runAsync(() async => initialized());
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 150));
    expect(find.byType(Hole), findsNothing);
    expect(log.where((l) => l.startsWith('resize')).length, 1);

    windows.resizeError = null;
    await tester.pump(const Duration(seconds: 1)); // backoff ends
    await tester.pump(const Duration(milliseconds: 10)); // placed again
    await tester.pump();
    expect(find.byType(Hole), findsOneWidget);
    expect(log.where((l) => l.startsWith('resize')).length, 2);
  });

  testWidgets('a failed move back to where the plane is shows the hole', (
    tester,
  ) async {
    await tester.runAsync(setUpPlayer);
    await tester.pumpWidget(at(Offset.zero));
    await tester.runAsync(() async => initialized());
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 150));
    expect(find.byType(Hole), findsOneWidget);

    windows.resizeError = PlatformException(code: 'x');
    await tester.pumpWidget(at(const Offset(100, 50)));
    await tester.pump(const Duration(milliseconds: 150)); // the move fails
    await tester.pump();
    expect(find.byType(Hole), findsNothing);

    windows.resizeError = null;
    await tester.pumpWidget(at(Offset.zero)); // where the plane still is
    await tester.pump();
    expect(find.byType(Hole), findsOneWidget);
    await tester.pump(const Duration(seconds: 1)); // let the backoff end
    expect(find.byType(Hole), findsOneWidget);
  });

  testWidgets('losing the window (app hidden) removes the hole', (
    tester,
  ) async {
    await tester.runAsync(setUpPlayer);
    await tester.pumpWidget(at(Offset.zero));
    await tester.runAsync(() async => initialized());
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 150));
    expect(find.byType(Hole), findsOneWidget);

    await tester.runAsync(() async {
      native.lifecycle.add('hidden');
      await Future<void>.delayed(const Duration(milliseconds: 20));
    });
    await tester.pump();
    expect(find.byType(Hole), findsNothing);
  });
}
