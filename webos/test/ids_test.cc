// Whose "unloadCompleted" is it? One wrong answer must not release a window
// early, nor spread to later pipelines.
#include "fake_ndl.h"
static double secs(std::function<bool()> done, double max = 6) {
  gint64 t = g_get_monotonic_time();
  while (!done() && (g_get_monotonic_time() - t) < max * 1e6) {
    idle();
    g_usleep(500);
  }
  return (g_get_monotonic_time() - t) / 1e6;
}
static void old(int back, const char* n = "unloadCompleted") {
  emit(0, event(n, idOf(0, back)));
}
// One player on slot 0; each hide() and next() is an unload and a load.
struct One : Rig {
  int64_t a;
  One() { a = create(); }
  void hide() {
    aux("unload", a);
    idle();
  }
  int n() { return replied("unload"); }
  void next() {
    aux("reload", a);
    idle();
  }
  bool full() {
    int k = n();
    double t = secs([&] { return n() > k; });
    return t > 2.8 && t < 3.8;
  }
  bool quick() {
    int k = n();
    unloaded(0);
    return n() == k + 1;
  }
};
int main() {
  setenv("FLUTTER_APP_ID", "app", 1);
  {
    One r;
    emit(0, LOADED);
    r.hide();
    check("normal: quick", r.quick());
    r.next();
    r.hide();
    check("closed before any event: quick", r.quick());
    r.next();
    emit(0, LOADED);
    r.hide();
    check("and the next: quick", r.quick());
  }
  for (auto n : {"loadCompleted", "sourceInfo", "playing"}) {
    One r;
    emit(0, LOADED);
    r.hide();
    r.quick();
    r.next();
    old(1, n);
    r.hide();
    int k = r.n();
    old(1);
    old(1);
    check(std::string("path a: a late ") + n +
              " and a repeated unloadCompleted do not confirm the next",
          r.n() == k);
    check("its own does", r.quick());
    r.next();
    r.hide();
    k = r.n();
    old(1);
    check("nor does it shift", r.n() == k);
    check("the one after is confirmed", r.quick());
  }
  for (auto n : {"loadCompleted", "sourceInfo", "playing"}) {
    One r;
    r.hide();
    check("silent, no event: 3 s", r.full());
    r.next();
    old(1, n);
    r.hide();
    int k = r.n();
    old(1);
    check(
        std::string("path b: a late ") + n +
            " and unloadCompleted of a silent pipeline do not confirm the next",
        r.n() == k);
    check("its own does", r.quick());
  }
  {
    One r;
    emit(0, LOADED);
    r.hide();
    r.quick();
    r.next();
    emit(0, LOADED);
    old(1, "loadCompleted");
    r.hide();
    int k = r.n();
    old(1);
    check("a late loadCompleted after its own: no early confirmation",
          r.n() == k);
    check("its own does", r.quick());
  }
  {
    One r;
    r.hide();
    r.full();
    r.next();
    emit(0, LOADED);
    old(1, "loadCompleted");
    r.hide();
    int k = r.n();
    old(1);
    check("the same of a silent one", r.n() == k);
    check("its own does", r.quick());
  }
  {
    One r;
    r.hide();
    r.full();
    for (int i = 0; i < 4; i++) {
      r.next();
      r.hide();
      int k = r.n();
      old(1);
      check("shift by one, silent pipeline " + S(i + 2) +
                ": the event of the one before does not confirm it",
            r.n() == k);
      check("it takes 3 s", r.full());
    }
    r.next();
    r.hide();
    old(1);
    check("until its own comes", r.quick());
    r.next();
    r.hide();
    check("then all is quick again", r.quick());
  }
  {
    One r;
    for (int i = 0; i < 3; i++) {
      r.hide();
      r.full();
      r.next();
    }
    r.hide();
    int k = r.n();
    old(2);
    old(3);
    old(1);
    old(2);
    check(
        "three silent ones, their events late, in any order and repeated: none "
        "confirms the fourth",
        r.n() == k);
    check("its own does", r.quick());
  }
  {
    One r;
    emit(0, LOADED);
    r.hide();
    r.quick();
    old(0);
    r.next();
    old(1);
    r.hide();
    int k = r.n();
    old(1);
    old(1);
    check("repeated while hidden, loading and closing: does not confirm",
          r.n() == k);
    check("its own does", r.quick());
    old(0);
    r.next();
    emit(0, LOADED);
    r.hide();
    k = r.n();
    old(1);
    check("nor the next", r.n() == k);
    check("its own does", r.quick());
  }
  for (bool known : {true, false})
    for (bool refused : {true, false}) {
      One r;
      if (known) emit(0, LOADED);
      if (refused) refuse = {"unload"};
      emit(0, GONE);
      refuse.clear();
      std::string w = std::string(known ? "" : ", id never seen") +
                      (refused ? ", unload refused" : "");
      if (!refused) {
        r.hide();
        int k = r.n();
        check("taken by the system" + w + ": its own event confirms",
              k == 0 && r.quick());
        continue;
      }
      r.next();
      r.hide();
      int k = r.n();
      old(1);
      check("taken by the system" + w +
                ": its late event does not confirm the next",
            r.n() == k);
      check("its own does", r.quick());
    }
  {
    One r;
    emit(0, LOADED);
    unloaded(0);
    r.hide();
    check("unloaded by the system on its own: 3 s, no hang", r.full());
    r.next();
    r.hide();
    int k = r.n();
    old(1);
    check("and its event, repeated, does not confirm the next", r.n() == k);
  }
  {
    One r;
    for (int i = 0; i < 3; i++) {
      emit(0, event("loadCompleted", "_x"));
      r.hide();
      int k = r.n();
      unloaded(0, "_x");
      check("an id used again: load " + S(i + 1), r.n() == (i ? k : k + 1));
      if (i) check("takes 3 s", r.full());
      r.next();
    }
    emit(0, event("loadCompleted", "_x"));
    check("and plays", times(r.a, "mediaId") == 4);
  }
  {
    One r;
    auto none = [] {
      unloadSeen(0);
      emit(0, "{\"unloadCompleted\":{}}");
    };
    for (int i = 0; i < 2; i++) {
      emit(0, "{\"loadCompleted\":{}}");
      r.hide();
      int k = r.n();
      none();
      check("a platform that sends no ids: quick", r.n() == k + 1);
      r.next();
    }
    emit(0, LOADED);
    r.hide();
    int k = r.n();
    none();
    check("but an event without one does not count next to ids", r.n() == k);
  }
  {
    One r;
    int64_t b = r.a;
    send("dispose", TextureMessage(b));
    secs([] { return replied("dispose") == 1; });
    spin(20);
    r.a = r.create();
    old(1, "loadCompleted");
    r.hide();
    int k = r.n();
    old(1);
    check("a new player on the slot of a silent one: no early confirmation",
          r.n() == k);
    check("its own does", r.quick());
  }
  return finish();
}
