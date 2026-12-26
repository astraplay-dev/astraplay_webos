// The playback speed: a refusal, at once or by error 701, does not end the
// player, and the last speed that the platform took is the one that counts.
#include "fake_clock.h"

struct Speed : Rig {
  int64_t id;
  Speed() {
    id = create();
    loaded();
    p->Play(TextureMessage(id));
    advance(1000);  // The timers of the load.
    clear();
  }
  void loaded() {
    emit(0, SRC);
    emit(0, LOADED);
  }
  void reload() {
    aux("unload", id);
    unloaded(0);
    aux("reload", id);
  }
  std::string set(double speed) {
    return send("setPlaybackSpeed", PlaybackSpeedMessage(id, speed));
  }
  void clear() {
    ndl.clear();
    ev[id].clear();
  }
  bool alive() {
    return !has(id, "onError") && !has(id, "ERROR") &&
           p->getVideoPlayer(id) != nullptr;
  }
};

static const std::string REFUSED = "speed_failed: ";
// Calls with exactly this speed.
static long rate(const std::string& speed) {
  return std::count(ndl.begin(), ndl.end(), "0:rate " + speed);
}
// After this long without a 701 a change counts as confirmed.
static void confirmed() { advance(3100); }

int main() {
  setenv("FLUTTER_APP_ID", "app", 1);
  {
    Speed r;
    check("a speed is sent once", r.set(1.5) == "" && r.set(1.5) == "" &&
                                      count("rate 1.5") == 1);
    confirmed();
    refuse = {"rate"};
    check("a refusal at once fails the call", r.set(2).find(REFUSED) == 0);
    refuse.clear();
    emit(0, error("701"));
    check("error 701 after it: nothing is told, the player goes on",
          r.alive() && ev[r.id].empty());
    r.clear();
    check("the speed is still the one before",
          r.set(1.5) == "" && !count("rate"));
    check("the refused one is asked again",
          r.set(2) == "" && count("rate 2") == 1);
  }
  {
    Speed r;
    r.set(1.5);
    confirmed();
    r.set(2);
    r.clear();
    emit(0, error("\"701\""));
    check("error 701 alone: Dart is told the speed that counts",
          r.alive() && ev[r.id] == std::vector<std::string>{
                                       "speedRefused refused=2 speed=1.5"});
    emit(0, error("701"));
    check("a second one tells nothing new", ev[r.id].size() == 1);
    check("the speed is the one before", r.set(1.5) == "" && !count("rate"));
    r.set(1);
    check("back to normal is sent", count("rate 1") == 1);
  }
  {
    Speed r;
    emit(0, error("701"));
    check("error 701 without a change of the speed is ignored",
          r.alive() && ev[r.id].empty());
    emit(0, error("100"));
    check("other errors still end the player", has(r.id, "ERROR 100"));
  }
  {
    Speed r;
    r.set(1.5);
    r.reload();
    emit(0, error("701"));
    check("while loading there is no speed to take back", ev[r.id].back() ==
                                                              "bufferingStart");
    check("a speed set while loading waits",
          r.set(2) == "" && !count("rate 2"));
    r.clear();
    refuse = {"rate"};
    r.loaded();
    refuse.clear();
    check("refused after the load: Dart is told, the player goes on",
          count("rate 2") == 1 && r.alive() &&
              times(r.id, "speedRefused refused=2 speed=1") == 1);
    r.reload();
    r.clear();
    r.loaded();
    check("the next load does not try it again", !count("rate"));
  }
  {
    Speed r;
    r.reload();
    r.set(2);
    r.clear();
    r.loaded();
    check("a speed set while loading is sent once loaded",
          count("rate 2") == 1 && !has(r.id, "speedRefused"));
    emit(0, error("701"));
    check("and taken back by error 701",
          has(r.id, "speedRefused refused=2 speed=1"));
  }
  // LG does not say which change a 701 is about, nor that one was taken.
  {
    Speed r;
    r.set(1.5);
    r.set(1);
    r.clear();
    emit(0, error("701"));
    check("1.5, 1, then 701: ignored at 1.0", ev[r.id].empty() && r.alive());
    r.reload();
    r.loaded();
    check("and a reload plays at 1.0", !count("rate"));
  }
  {
    Speed r;
    r.set(1.5);
    r.set(2);
    r.set(1);
    r.clear();
    emit(0, error("701"));
    emit(0, error("701"));
    check("1.5, 2, 1, then two 701: ignored at 1.0",
          ev[r.id].empty() && r.alive());
    r.reload();
    r.loaded();
    check("and a reload plays at 1.0", !count("rate"));
  }
  {
    Speed r;
    r.set(1.5);
    confirmed();
    refuse = {"rate"};
    r.set(2);
    refuse.clear();
    r.set(1.25);
    r.clear();
    emit(0, error("701"));
    check("2 refused at once, 1.25 taken, then 701: 1.0 for the TV and Dart",
          rate("1") == 1 && r.alive() &&
              ev[r.id] == std::vector<std::string>{
                              "speedRefused refused=1.25 speed=1"});
    emit(0, error("701"));
    check("a second one tells nothing new",
          ev[r.id].size() == 1 && rate("1") == 1);
    r.reload();
    r.loaded();
    check("and a reload plays at 1.0", count("rate") == 1);
  }
  {
    Speed r;
    r.set(1.5);
    advance(2000);
    r.set(2);
    r.clear();
    refuse = {"rate"};
    emit(0, error("701"));
    check("two changes within 3 s, then 701: 1.0, also if that is refused",
          rate("1") == 1 && r.alive() &&
              ev[r.id] == std::vector<std::string>{
                              "speedRefused refused=2 speed=1"});
    refuse.clear();
    check("the next change is sent", r.set(1.5) == "" && rate("1.5") == 1);
    confirmed();
    emit(0, error("701"));
    check("a 701 long after a single change is about that one",
          times(r.id, "speedRefused refused=1.5 speed=1") == 1);
  }
  return finish();
}
