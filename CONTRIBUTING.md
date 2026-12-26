# Contributing

## Set up

1. Install the `flutter-webos` SDK (LG's fork of Flutter for webOS TV). Native
   builds need Ubuntu 22.04 or 24.04 (or LG's `devcontainer`), the webOS NDK
   and the `ares-cli` tools. The package is developed with `flutter-webos`
   3.47.9 and webOS NDK 11.4.0.
2. Clone `astraplay` and `astraplay_vast` next to this repository. The example
   depends on them by path (`../../astraplay` and `../../astraplay_vast`), and
   `flutter pub get` resolves the example too:

   ```sh
   git clone https://github.com/astraplay-dev/astraplay_webos
   git clone https://github.com/astraplay-dev/astraplay
   git clone https://github.com/astraplay-dev/astraplay_vast
   cd astraplay_webos && flutter pub get
   ```

3. `flutter test` runs the Dart tests on any host with Flutter 3.44 or later.
4. `cd example && flutter test` runs the example's tests.

## Checks before a pull request

```sh
dart format --output=none --set-exit-if-changed .
flutter analyze lib test example/lib example/test
flutter test
(cd example && flutter test)
webos/test/run.sh
dart pub publish --dry-run
```

## Rules

- **Dart changes need tests.** Fix a bug by writing a failing test first.
- **Native changes (`webos/`) need a test in [`webos/test`](webos/test/README.md).**
  Those tests run the real C++ code on a normal Linux computer against stand-ins
  for LG's libraries, and need no LG SDK.
- **CI does not build for a TV.** A build with `flutter-webos` needs LG's SDK and
  NDK, which CI does not have: run `cd example && flutter-webos build webos --debug`
  before a pull request.
- **After `dart run pigeon --input pigeons/messages.dart` run
  `dart format lib`.** Pigeon's output is not formatted the way CI checks.
- **Code in the README and `doc/`** has a copy in `test/readme_snippets_test.dart`,
  which checks that it compiles. Change both.
- Do not add git or path dependencies to the package, and do not depend on LG's
  `webos_service_bridge` or `webos_navigation`; apps inject them through hooks.
- Keep the copyright header on every file copied from LG. Do not copy a file
  whose notice calls it confidential or proprietary, such as `NDL_media.h`.

## Branches and commits

`main` is always ready to release. Work on a short-lived branch, such as
`feat/chapter-markers` or `fix/seek-at-end`, and open a pull request to `main`.
Pull requests are squashed, so the title becomes the commit. Titles follow
[Conventional Commits](https://www.conventionalcommits.org): `feat: ...`,
`fix: ...`, `docs: ...`, with a `!` for a breaking change (`feat!: ...`).

## Versions

Versions follow Dart's rules before 1.0.0: `0.1.1` adds features or fixes,
`0.2.0` breaks something. Add your change to `CHANGELOG.md` under
`## Unreleased`. Each release is a tag `vX.Y.Z` on `main` with a GitHub Release.

## Release checklist

1. Publish `astraplay` and `astraplay_vast` first, if the example needs their
   new versions.
2. Set the version in `pubspec.yaml`, add its entry to `CHANGELOG.md`, and update
   the constraint under "Install" in the README if it no longer fits.
3. Run `flutter pub get` in `example`, so that its `pubspec.lock` has the new
   version.
4. Check that CI passes and that the GitHub links in the README, `doc/`,
   CHANGELOG and `pubspec.yaml` open.
5. Run `dart pub publish --dry-run` on a clean tree, then publish.

## Merging upstream LG changes

The fork point is recorded in [`UPSTREAM.md`](UPSTREAM.md). To merge later LG
work: diff `packages/video_player_drm` in `lg-flutter-webos/plugins` between
that commit and upstream `main`, apply the changes by hand to `webos/`,
`pigeons/` and `lib/src/hole.dart`, regenerate the Pigeon output, run the checks
above, and update the commit SHA in `UPSTREAM.md`.

## Maintainers

Maintainers with release rights:

- `dev-vyas27`

A second maintainer with release rights is still needed, so that a release does
not depend on one person.
