// Network errors with and without retrying.
#include "fake_ndl.h"
int main() {
  setenv("FLUTTER_APP_ID", "app", 1);
  auto retry = [](CreateMessage& m) { m.set_retry_network_errors(true); };
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    emit(0, error("300"));
    check("off: the error is reported",
          has(a, "ERROR 300") && !has(a, "networkError"));
  }
  for (auto code : {"300", "400", "401", "402", "403", "\"300\""}) {
    Rig r;
    int64_t a = r.create(retry);
    emit(0, SRC);
    emit(0, LOADED);
    r.p->Play(TextureMessage(a));
    emit(0, at(20000));
    ndl.clear();
    emit(0, error(code));
    check(std::string("on, ") + code + ": no error, buffering, unloaded",
          has(a, "networkError played=20000") && !has(a, "rror 300") &&
              !has(a, "onError") && ev[a].back() == "onUnloaded" &&
              count("unload") == 1);
    emit(0, error(code));
    check("the same pipeline reports it once", times(a, "networkError") == 1);
    r.aux("unload", a);
    idle();
    check("Dart waits for the unload",
          !replied("unload") && count("unload") == 1);
    unloaded(0);
    check("then goes on", replied("unload") == 1);
    check("the position is kept",
          r.p->Position(TextureMessage(a)).value().position() == 20000);
    r.aux("reload", a);
    check("reload starts there",
          loadOption.find("\"start\":20000") != std::string::npos);
    emit(0, LOADED);
    check("and plays", ndl.back() == "0:play");
    emit(0, at(20200));
    emit(0, error(code));
    check("a second failure is reported again", times(a, "networkError") == 2);
    unloaded(0);
    ev.clear();
    r.aux("giveUp", a);
    idle();
    check("giving up: buffering ends, the error, the player is gone",
          has(a, "bufferingEnd") && times(a, "onError") == 1 &&
              times(a, "ERROR") == 1 && replied("giveUp") == 1);
    r.aux("giveUp", a);
    check("again: nothing", times(a, "ERROR") == 1 && replied("giveUp") == 2);
  }
  for (auto code : {"100", "104", "200", "201", "202", "203", "204", "301",
                    "500", "506", "601", "1000", "40000"}) {
    Rig r;
    int64_t a = r.create(retry);
    emit(0, LOADED);
    emit(0, error(code));
    check(std::string("on, ") + code + " is not a network error: reported",
          has(a, std::string("ERROR ") + code) && !has(a, "networkError"));
  }
  {
    Rig r;
    int64_t a = r.create(retry);
    emit(0, error("300"));
    unloaded(0);
    r.aux("reload", a);
    emit(0, SRC);
    emit(0, LOADED);
    check("the first load can be retried, initialized comes later",
          has(a, "initialized") && !has(a, "ERROR"));
  }
  {
    Rig r;
    int64_t a = r.create(retry);
    emit(0, SRC);
    emit(0, LOADED);
    r.p->Play(TextureMessage(a));
    emit(0, error("300"));
    r.p->Pause(TextureMessage(a));
    r.p->SeekTo(PositionMessage(a, 7000), [](auto) {});
    unloaded(0);
    ndl.clear();
    r.aux("reload", a);
    emit(0, LOADED);
    check("pause and seek during the wait are kept",
          loadOption.find("\"start\":7000") != std::string::npos &&
              !count("play"));
  }
  {
    Rig r;
    int64_t a = r.create(retry);
    emit(0, LOADED);
    emit(0, error("300"));
    send("dispose", TextureMessage(a));
    idle();
    check("dispose during the wait waits for the unload", !replied("dispose"));
    unloaded(0);
    check("and replies", replied("dispose") == 1);
  }
  auto at0 = [](Rig& r, int64_t a) {
    emit(0, at(0));
    emit(0, error("300"));
    unloaded(0);
    r.aux("reload", a);
  };
  {
    Rig r;
    int64_t a = r.create([&](CreateMessage& m) {
      retry(m);
      m.set_start_position((int64_t)90000);
    });
    emit(0, SRC);
    at0(r, a);
    check(
        "time 0 before a failed first load: the retry still starts at the "
        "start position",
        loadOption.find("\"start\":90000") != std::string::npos);
    emit(0, LOADED);
    emit(0, at(95000));
    emit(0, error("300"));
    unloaded(0);
    r.aux("reload", a);
    at0(r, a);
    check("and a later one where playback was",
          loadOption.find("\"start\":95000") != std::string::npos);
    emit(0, LOADED);
    emit(0, at(96000));
    r.p->SeekTo(PositionMessage(a, 3000), [](auto) {});
    emit(0, at(4000));
    emit(0, error("300"));
    unloaded(0);
    r.aux("reload", a);
    check("but a seek back counts",
          loadOption.find("\"start\":4000") != std::string::npos);
  }
  {
    Rig r;
    int64_t a = r.create(retry);
    emit(0, SRC);
    emit(0, LOADED);
    r.p->Play(TextureMessage(a));
    auto fail = [&](int ms) {
      emit(0, at(ms));
      emit(0, error("300"));
      unloaded(0);
      r.aux("reload", a);
      emit(0, LOADED);
      return ev[a];
    };
    auto played = [&](int ms) {
      fail(ms);
      std::string l;
      for (auto& x : ev[a])
        if (x.find("networkError") == 0) l = x;
      return l;
    };
    check("how long it played: from the start",
          played(200000) == "networkError played=200000");
    check("from the reload", played(204000) == "networkError played=4000");
    r.p->SeekTo(PositionMessage(a, 50000), [](auto) {});
    check("from a seek back", played(62000) == "networkError played=12000");
    r.p->SeekTo(PositionMessage(a, 300000), [](auto) {});
    check("not the part a seek skipped",
          played(301000) == "networkError played=1000");
    check("nothing", played(301000) == "networkError played=0");
  }
  return finish();
}
