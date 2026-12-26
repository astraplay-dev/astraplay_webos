// A clock that only moves when a test moves it. The plugin reads the time and
// makes its timers through GLib; the two functions below take the place of
// GLib's own in the whole program. Do not use spin() with it.
#pragma once

#include <set>

#include "fake_ndl.h"

static gint64 g_now = 1000000;  // microseconds
static std::multiset<gint64> g_due;

struct FakeTimer {
  GSource source;
  gint64 due;
};

extern "C" {
gint64 g_get_monotonic_time() { return g_now; }

GSource* g_timeout_source_new(guint ms) {
  static GSourceFuncs functions = {
      [](GSource* s, gint* wait) -> gboolean {
        *wait = -1;
        return reinterpret_cast<FakeTimer*>(s)->due <= g_now;
      },
      [](GSource* s) -> gboolean {
        return reinterpret_cast<FakeTimer*>(s)->due <= g_now;
      },
      [](GSource*, GSourceFunc call, gpointer data) -> gboolean {
        return call(data);
      },
      [](GSource* s) {
        g_due.erase(g_due.find(reinterpret_cast<FakeTimer*>(s)->due));
      },
      nullptr,
      nullptr};
  GSource* source = g_source_new(&functions, sizeof(FakeTimer));
  reinterpret_cast<FakeTimer*>(source)->due = g_now + gint64{ms} * 1000;
  g_due.insert(g_now + gint64{ms} * 1000);
  return source;
}
}

// Moves the clock, and stops at every timer on the way.
static void advance(gint64 ms) {
  const gint64 end = g_now + ms * 1000;
  idle();
  for (;;) {
    const auto next = g_due.upper_bound(g_now);
    if (next == g_due.end() || *next > end) break;
    g_now = *next;
    idle();
  }
  g_now = end;
  idle();
}
