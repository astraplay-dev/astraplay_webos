// The plugin is destroyed while its "destroy the disposed players" callback is
// still queued, and the main loop goes on.
#include "fake_ndl.h"
int main() {
  setenv("FLUTTER_APP_ID", "app", 1);
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    bool done = false;
    send("dispose", TextureMessage(a), &done);
    if (!done) {
      deliver(0, event("unloadCompleted", "_a"));
      g_main_context_iteration(nullptr, false);
    }  // The confirmation; its callback stays queued.
    r.p.reset();
    idle();
    check(
        "plugin destroyed with a queued callback: no use after free, dispose "
        "replied once",
        done);
  }
  return finish();
}
