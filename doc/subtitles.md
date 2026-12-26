# Subtitle files and style

The TV draws the subtitles. For the tracks inside a stream see
[Audio and subtitle tracks](tracks.md).

```dart
await WebosVideoPlayer.setSubtitleSource(
  controller,
  Uri.parse('https://example.com/movie.en.smi'),
  preferredEncodings: 'UTF-8',
);
await WebosVideoPlayer.setSubtitleEnabled(controller, true);
await WebosVideoPlayer.setSubtitleStyle(
  controller,
  const WebosSubtitleStyle(color: WebosSubtitleColor.yellow, fontSize: 3),
);
```

## Files

LG's guide does not say whether a subtitle file must also be selected. Try the code above
first. If no text appears, select the file too:

```dart
await WebosVideoPlayer.selectExternalSubtitle(controller);
```

- The package never selects a file by itself. `selectExternalSubtitle` and
  `selectSubtitleTrack` replace each other.
- LG's guide shows an SMI file and does not list the supported formats.
- Always pass `preferredEncodings`: LG does not document what happens without it. It is
  passed on as it is: names separated by commas, such as `EUC-KR,WINDOWS-1252`.
- A TV that accepts the file can still fail to fetch or read it. That is not reported.

## Style

`WebosSubtitleStyle`, with the values that LG documents:

| Name | Type | Default | Meaning |
|---|---|---|---|
| `color` | `WebosSubtitleColor?` | `null` | `yellow`, `red`, `white`, `green` or `blue` |
| `fontSize` | `int?` | `null` | A level, not pixels: 0 (very small) to 4 (very large) |
| `position` | `int?` | `null` | A level, not pixels: -2 (lowest) to 5 (highest) |
| `encoding` | `WebosSubtitleEncoding?` | `null` | The character encoding of the file, from LG's list |

- A field left null keeps what was set before.
- A size or position outside its range throws a `RangeError`.

## When the TV refuses

- If the platform refuses a value the call fails with a `PlatformException`. The package
  then remembers the earlier value and sends it after a [reload](reloads.md). LG does not
  document what the TV shows until then.
- Until the pipeline has loaded, the calls complete at once, are applied later, and a
  refusal only reaches the log. That can still be so right after `initialize()` completes,
  and again during every reload.
