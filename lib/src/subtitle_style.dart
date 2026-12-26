import 'package:flutter/foundation.dart' show internal;

// The values below are the ones LG documents for the NDL_MediaSetSubtitle...
// calls in "webOS NDK API Reference Guide" p. 37-40. NDL_media.h lists none.

/// A subtitle text colour. LG documents these five.
enum WebosSubtitleColor {
  // P. 37 lists the names capitalised, but its example call passes "white", so
  // the lower-case enum name is sent.

  /// Yellow.
  yellow,

  /// Red.
  red,

  /// White.
  white,

  /// Green.
  green,

  /// Blue.
  blue,
}

/// A character encoding of subtitle files, from LG's documented list.
enum WebosSubtitleEncoding {
  // P. 38-39, spelled exactly as printed there.

  /// `EUCKR`.
  eucKr('EUCKR'),

  /// `ISO6397`, spelled as LG's guide prints it.
  iso6397('ISO6397'),

  /// `ISO8859-1`.
  iso8859_1('ISO8859-1'),

  /// `ISO8859-2`.
  iso8859_2('ISO8859-2'),

  /// `ISO8859-3`.
  iso8859_3('ISO8859-3'),

  /// `ISO8859-4`.
  iso8859_4('ISO8859-4'),

  /// `ISO8859-5`.
  iso8859_5('ISO8859-5'),

  /// `ISO8859-6`.
  iso8859_6('ISO8859-6'),

  /// `ISO8859-7`.
  iso8859_7('ISO8859-7'),

  /// `ISO8859-8`.
  iso8859_8('ISO8859-8'),

  /// `ISO8859-9`.
  iso8859_9('ISO8859-9'),

  /// `ISO8859-11`.
  iso8859_11('ISO8859-11'),

  /// `WINDOWS-1250`.
  windows1250('WINDOWS-1250'),

  /// `WINDOWS-1251`.
  windows1251('WINDOWS-1251'),

  /// `WINDOWS-1252`.
  windows1252('WINDOWS-1252'),

  /// `WINDOWS-1253`.
  windows1253('WINDOWS-1253'),

  /// `WINDOWS-1254`.
  windows1254('WINDOWS-1254'),

  /// `WINDOWS-1255`.
  windows1255('WINDOWS-1255'),

  /// `WINDOWS-1256`.
  windows1256('WINDOWS-1256'),

  /// `UTF-8`.
  utf8('UTF-8'),

  /// `UTF-16BE`.
  utf16be('UTF-16BE'),

  /// `UTF-16LE`.
  utf16le('UTF-16LE'),

  /// `UTF-32`.
  utf32('UTF-32'),

  /// `UTF-32BE`.
  utf32be('UTF-32BE'),

  /// `UTF-32LE`.
  utf32le('UTF-32LE'),

  /// `BIG5`.
  big5('BIG5'),

  /// `GB2312`.
  gb2312('GB2312'),

  /// `CP874`.
  cp874('CP874');

  const WebosSubtitleEncoding(this.value);

  /// The name sent to the platform.
  final String value;
}

/// How the platform draws subtitles. A null field is left as it is.
class WebosSubtitleStyle {
  /// Creates a style.
  const WebosSubtitleStyle({
    this.color,
    this.fontSize,
    this.position,
    this.encoding,
  });

  /// The smallest [fontSize], "very small" (p. 39 of LG's guide).
  static const int minFontSize = 0;

  /// The largest [fontSize], "very large" (p. 39 of LG's guide).
  static const int maxFontSize = 4;

  /// The lowest [position], "downward" (p. 40 of LG's guide).
  static const int minPosition = -2;

  /// The highest [position], "upward" (p. 40 of LG's guide).
  static const int maxPosition = 5;

  /// Text colour.
  final WebosSubtitleColor? color;

  /// Size level, from [minFontSize] to [maxFontSize]. Not pixels.
  final int? fontSize;

  /// Vertical position level, from [minPosition] to [maxPosition]. Not pixels.
  final int? position;

  /// Character encoding of the subtitle file.
  final WebosSubtitleEncoding? encoding;

  /// Throws a [RangeError] if a level is outside LG's documented range.
  @internal
  void checkRanges() {
    final int? size = fontSize, pos = position;
    if (size != null) {
      RangeError.checkValueInInterval(
        size,
        minFontSize,
        maxFontSize,
        'fontSize',
      );
    }
    if (pos != null) {
      RangeError.checkValueInInterval(
        pos,
        minPosition,
        maxPosition,
        'position',
      );
    }
  }
}
