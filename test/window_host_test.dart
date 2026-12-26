import 'package:astraplay_webos/src/window_host.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();
  const channel = MethodChannel('webos/exported_windows');
  final log = <MethodCall>[];

  setUp(() {
    log.clear();
    TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger
        .setMockMethodCallHandler(channel, (call) async {
          log.add(call);
          return call.method == 'create' ? '_Window_Id_1' : null;
        });
  });

  test('create, resize with rounded rects, dispose', () async {
    final host = MethodChannelWindowHost();
    expect(await host.create(), '_Window_Id_1');
    await host.resize(
      '_Window_Id_1',
      const Size(1920, 800),
      const Rect.fromLTWH(0.4, 10.6, 1280, 720),
    );
    await host.dispose('_Window_Id_1');
    expect(log.map((c) => c.method), ['create', 'resize', 'dispose']);
    expect(log[1].arguments, {
      'windowId': '_Window_Id_1',
      'srcRect': [0, 0, 1920, 800],
      'dstRect': [0, 11, 1280, 720],
    });
    expect(log[2].arguments, {'windowId': '_Window_Id_1'});
  });

  test('an unknown source size sends LG\'s srcRect-only resize', () async {
    await MethodChannelWindowHost().resize(
      '_Window_Id_1',
      Size.zero,
      const Rect.fromLTWH(10, 20, 640, 360),
    );
    expect(log.single.arguments, {
      'windowId': '_Window_Id_1',
      'srcRect': [10, 20, 640, 360],
    });
  });
}
