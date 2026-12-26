#!/usr/bin/env bash
# Builds the plugin's native code against the stubs in stub/ and runs the tests
# on this computer. See README.md.
#
#   run.sh [-s address|thread] [-c COMMIT] [TEST ...]
#
#   -s  one sanitizer only; by default both run
#   -c  test the native code of COMMIT instead of the working tree
#   TEST is a name such as unload, or race. Default: all of them.
#
# Environment: CXX (clang++), BUILD_DIR (build/native-test), RACE_SEEDS ("1 2 3 4"),
# EXTRA_CXXFLAGS.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
sanitizers="address thread"
commit=
while getopts "s:c:" option; do
  case $option in
    s) sanitizers=$OPTARG ;;
    c) commit=$OPTARG ;;
    *) exit 2 ;;
  esac
done
shift $((OPTIND - 1))
if [ $# -gt 0 ]; then
  tests=$*
else
  tests="teardown player payload speed settings start retry live drm log forward unload ids clock race"
fi
cxx=${CXX:-clang++}
out=${BUILD_DIR:-$root/build/native-test}
glib_cflags=$(pkg-config --cflags glib-2.0)
glib_libs=$(pkg-config --libs glib-2.0)

src=$root/webos
if [ -n "$commit" ]; then
  src=$out/source-$commit
  rm -rf "$src"
  mkdir -p "$src"
  git -C "$root" archive "$commit" webos | tar -x -C "$src" --strip-components=1
fi

failed=0
for sanitizer in $sanitizers; do
  dir=$out/$sanitizer
  rm -rf "$dir"
  mkdir -p "$dir"
  export TMPDIR=$dir
  case $sanitizer in
    address) flags="-fsanitize=address,undefined -fno-sanitize-recover=undefined" ;;
    thread) flags="-fsanitize=thread" ;;
    *) echo "unknown sanitizer: $sanitizer" >&2; exit 2 ;;
  esac
  flags="-std=c++17 -g -O1 -Wall -Wno-mismatched-tags -Wno-reorder-ctor
    -Wno-unused-function -Wno-unused-variable
    -Wno-unused-result $flags ${EXTRA_CXXFLAGS:-}
    -I$here/stub -I$here -I$src -I$src/include $glib_cflags"

  jobs=()
  for file in "$src"/*.cc; do
    # shellcheck disable=SC2086
    $cxx $flags -c "$file" -o "$dir/$(basename "$file" .cc).o" &
    jobs+=($!)
  done
  for job in "${jobs[@]}"; do wait "$job"; done

  run() {  # NAME PROGRAM [ARGUMENT ...]
    local name=$1 log=$dir/$1.log status=0
    shift
    TSAN_OPTIONS="suppressions=$here/tsan.supp halt_on_error=0" \
      "$@" > "$log" 2>&1 || status=$?
    echo "$sanitizer $name: exit $status, $(grep -c '^ok' "$log" || true) checks passed"
    if [ $status -ne 0 ]; then
      grep -E '^FAIL|WARNING: Thread|ERROR: |runtime error' "$log" | head -20 || true
      echo "  log: $log"
    fi
    return $status
  }

  for test in $tests; do
    # shellcheck disable=SC2086
    $cxx $flags "$here/${test}_test.cc" "$dir"/*.o $glib_libs -lpthread \
      -o "$dir/$test"
    if [ "$test" = race ]; then
      for seed in ${RACE_SEEDS:-1 2 3 4}; do
        run "race-normal-$seed" "$dir/race" "$seed" 8 & normal=$!
        run "race-hostile-$seed" "$dir/race" "$seed" 8 hostile & hostile=$!
        wait $normal || failed=1
        wait $hostile || failed=1
      done
    else
      run "$test" "$dir/$test" ${SEQUENCES:+$SEQUENCES} || failed=1
    fi
  done
done
exit $failed
