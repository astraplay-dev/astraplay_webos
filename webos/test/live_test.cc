// Live streams: how they initialize, and that nothing sends one to an old
// position.
#include "fake_ndl.h"
static const std::string
    EMPTY = R"({"duration":0,"numVideoTracks":0,"numAudioTracks":0})",
    TRACKS = R"({"duration":0,"numVideoTracks":1,"numAudioTracks":1})",
    FULL = R"({"duration":600000,"numVideoTracks":1,"numAudioTracks":1})",
    YES = R"("seekable":true,"trickable":false,)";
static int64_t pos(Rig& r, int64_t a) {
  return r.p->Position(TextureMessage(a)).value().position();
}
static void seek(Rig& r, int64_t a, int64_t to) {
  r.p->SeekTo(PositionMessage(a, to), [](auto) {});
  idle();
}
static int64_t live(Rig& r, std::function<void(CreateMessage&)> f = nullptr) {
  int64_t a = r.create(f);
  emit(0, src(EMPTY, YES));
  emit(0, LOADED);
  r.p->Play(TextureMessage(a));
  spin(80);
  return a;
}
static bool noStart() {
  return loadOption.find("\"start\"") == std::string::npos;
}
int main() {
  setenv("FLUTTER_APP_ID", "com.webos.x", 1);
  setenv("FLUTTER_BUNDLE_PATH", ".", 1);
  // What tells "no duration yet" from "no duration": sourceInfo comes before
  // loadCompleted (guide p. 47).
  for (auto p : {EMPTY, TRACKS, std::string(R"({"numVideoTracks":1})"),
                 std::string(R"({"duration":-1,"numVideoTracks":1})"),
                 std::string(R"({"duration":1e999,"numVideoTracks":1})"),
                 std::string("")}) {
    Rig r;
    int64_t a = r.create();
    emit(0, src(p));
    emit(0, R"({"videoInfo":{"width":1280,"height":720,"mediaId":"_a"}})");
    check("no duration before loadCompleted: waits " + p,
          !has(a, "initialized"));
    emit(0, LOADED);
    check("still none at loadCompleted: initialized, live",
          times(a, "initialized") == 1 &&
              has(a, "initialized width=1280 live=1 duration=0"));
    spin(80);
    check("buffering ends, the pipeline is loaded",
          times(a, "bufferingEnd") == 1 && times(a, "onLoaded") == 1);
  }
  for (auto p : {EMPTY, TRACKS}) {
    Rig r;
    int64_t a = r.create();
    emit(0, src(p));
    emit(0, src(FULL));
    check("a video whose duration comes later: initialized with it",
          times(a, "initialized") == 1 && has(a, "live=0 duration=600000"));
    emit(0, LOADED);
    check("and not again", times(a, "initialized") == 1 && !has(a, "live=1"));
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, src(FULL));
    emit(0, src(EMPTY));
    emit(0, LOADED);
    check("an empty sourceInfo after the real one changes nothing",
          has(a, "live=0 duration=600000") && !has(a, "live=1"));
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, src(TRACKS, YES));
    emit(0, src(EMPTY));
    emit(0, LOADED);
    check("the fuller of two without a duration counts",
          has(a, "live=1 seekable=1 trickable=0"));
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    spin(80);
    check("no sourceInfo at all: not initialized, nothing is known",
          !has(a, "initialized"));
    emit(0, src(EMPTY));
    check("until it comes", has(a, "live=1"));
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, src(EMPTY));
    emit(0, LOADED);
    emit(0, src(FULL, YES));
    check("a duration after loadCompleted: not live after all",
          times(a, "initialized") == 1 &&
              ev[a].back() ==
                  "streamInfo live=0 seekable=1 trickable=0 duration=600000");
    emit(0, src(FULL, YES));
    check("told once", times(a, "streamInfo") == 1);
  }
  for (auto p : {FULL, EMPTY}) {
    Rig r;
    int64_t a = r.create();
    emit(0, src(p));
    emit(0, LOADED);
    spin(80);
    emit(0, "{\"bufferingStart\":{\"mediaId\":\"_a\"}}");
    int n = times(a, "bufferingEnd");
    emit(0, src(EMPTY));
    spin(80);
    check("a late sourceInfo that tells nothing does not end buffering",
          times(a, "bufferingEnd") == n);
  }
  {
    Rig r;
    int64_t a = live(r);
    emit(0, R"({"videoInfo":{"width":1280,"height":720,"mediaId":"_a"}})");
    emit(0, error("61440"));
    unloaded(0);
    idle();
    int n = times(a, "bufferingEnd");
    emit(0, R"({"videoInfo":{"width":1280,"height":720,"mediaId":"_a"}})");
    spin(80);
    check("nor does a videoInfo while it loads again",
          times(a, "bufferingEnd") == n);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, src(FULL, YES));
    check("seekable and trickable are passed on",
          has(a, "live=0 seekable=1 trickable=0"));
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, src(FULL));
    check("and left out when the platform does not send them",
          has(a, "initialized") && !has(a, "seekable") && !has(a, "trickable"));
  }
  {
    Rig r;
    int64_t a = r.create(
        [](CreateMessage& m) { m.set_start_position((int64_t)90000); });
    emit(0, src(EMPTY, YES));
    check("start position, until the stream is known to be live",
          pos(r, a) == 90000);
    emit(0, LOADED);
    check("then it is not reported", pos(r, a) == 0);
    r.p->Play(TextureMessage(a));
    emit(0, at(5000));
    check("the platform's position is", pos(r, a) == 5000);
    r.aux("unload", a);
    unloaded(0);
    r.aux("reload", a);
    check("nor used by a reload", noStart());
  }
  {
    Rig r;
    int64_t a = live(r);
    emit(0, at(300000));
    r.aux("unload", a);
    check("hidden: no old position", pos(r, a) == 0);
    seek(r, a, 7000);
    unloaded(0);
    r.aux("reload", a);
    check("reload has no start position", noStart());
    seek(r, a, 8000);
    ndl.clear();
    emit(0, src(EMPTY, YES));
    emit(0, LOADED);
    check("it plays on, seeks made meanwhile are dropped",
          count("play") == 1 && !count("seek"));
    spin(80);
    check("buffering ended, not initialized twice",
          times(a, "bufferingEnd") == 2 && times(a, "initialized") == 1 &&
              !has(a, "streamInfo"));
    emit(0, at(2000));
    check("an earlier position of the new load is reported", pos(r, a) == 2000);
  }
  {
    Rig r;
    int64_t a = live(r);
    emit(0, at(300000));
    ndl.clear();
    emit(0, GONE);
    unloaded(0);
    idle();
    check("taken by the system: loads again without a start position",
          count("load http") == 1 && noStart());
    (void)a;
  }
  {
    Rig r;
    int64_t a = live(r);
    emit(0, at(300000));
    ndl.clear();
    seek(r, a, 350000);
    check("a seek does nothing", !count("seek") && pos(r, a) == 300000);
  }
  {
    Rig r;
    int64_t a = live(r);
    r.p->SetLooping(LoopingMessage(a, true));
    emit(0, at(300000));
    ndl.clear();
    emit(0, "{\"endOfStream\":{\"mediaId\":\"_a\"}}");
    spin(50);
    check("the end of a looping live stream: completed, no seek to 0",
          times(a, "completed") == 1 && !count("seek") && pos(r, a) == 300000);
  }
  {
    Rig r;
    int64_t a = live(r);
    emit(0, at(300000));
    ndl.clear();
    emit(0, error("61440"));
    idle();
    check("a playing error: loads again instead of a seek to 0",
          count("unload") == 1 && !count("seek"));
    unloaded(0);
    idle();
    check("without a start position",
          count("load http") == 1 && noStart() && ev[a].back() != "completed");
    emit(0, src(EMPTY, YES));
    emit(0, LOADED);
    spin(80);
    check("and plays on",
          count("play") == 1 && times(a, "bufferingStart") == 2 &&
              times(a, "bufferingEnd") == 2 && times(a, "onLoaded") == 2);
  }
  // The same error on a normal video that plays: goes on where it was.
  {
    Rig r;
    int64_t a = r.create();
    emit(0, src(FULL));
    emit(0, LOADED);
    r.p->Play(TextureMessage(a));
    emit(0, at(300000));
    spin(80);
    ndl.clear();
    emit(0, error("61440"));
    check("a video: loads again, no seek to 0",
          count("unload") == 1 && !count("seek") && pos(r, a) == 300000);
    unloaded(0);
    idle();
    check("at the current position",
          count("load http") == 1 &&
              loadOption.find("\"start\":300000") != std::string::npos);
    emit(0, src(FULL));
    emit(0, LOADED);
    spin(80);
    check("and plays on", count("play") == 1 && !count("seek") &&
                              times(a, "bufferingStart") == 2 &&
                              times(a, "bufferingEnd") == 2 &&
                              times(a, "onLoaded") == 2);
    emit(0, at(1000));
    check("an early time of the new load is not reported", pos(r, a) == 300000);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, src(FULL));
    emit(0, LOADED);
    emit(0, at(300000));
    ndl.clear();
    emit(0, error("61440"));
    unloaded(0);
    idle();
    emit(0, LOADED);
    spin(80);
    check("a paused one stays paused", !count("play") && !has(a, "ERROR"));
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, src(FULL));
    emit(0, LOADED);
    r.p->Play(TextureMessage(a));
    emit(0, at(300000));
    emit(0, error("61440"));
    unloaded(0);
    idle();
    emit(0, src(FULL));
    emit(0, LOADED);
    emit(0, error("61440"));
    ndl.clear();
    seek(r, a, 120000);
    check("a seek during the wait is kept", pos(r, a) == 120000);
    unloaded(0);
    spin(2200);
    emit(0, src(FULL));
    emit(0, LOADED);
    check("and performed", count("load http") == 1 &&
                               (count("seek 120000") == 1) &&
                               pos(r, a) == 120000);
    emit(0, at(121000));
    seek(r, a, 60000);
    ndl.clear();
    emit(0, error("61440"));
    check("a seek back before the error counts", pos(r, a) == 60000);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, src(FULL));
    emit(0, LOADED);
    r.p->Play(TextureMessage(a));
    emit(0, at(300000));
    auto fail = [&] {
      ndl.clear();
      emit(0, at(300500));
      seek(r, a, 400000);
      emit(0, "{\"seekDone\":{\"mediaId\":\"_a\"}}");
      emit(0, at(400000));
      emit(0, error("61440"));
      unloaded(0);
      idle();
      bool now = count("load http") == 1;
      if (!now && !has(a, "ERROR")) spin(4200);
      emit(0, src(FULL));
      emit(0, LOADED);
      seek(r, a, 300000);
      return now;
    };
    bool n1 = fail(), n2 = fail(), n3 = fail();
    fail();
    check("a video: the same limit; what a seek skipped is not playback",
          n1 && !n2 && !n3 && times(a, "ERROR 61440 net") == 1);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, src(FULL));
    emit(0, LOADED);
    emit(0, at(300000));
    r.aux("unload", a);
    unloaded(0);
    r.aux("reload", a);
    emit(0, src(EMPTY));
    emit(0, LOADED);
    emit(0, at(301000));
    check("a video does not become live because a reload tells no duration",
          !has(a, "streamInfo"));
    r.aux("unload", a);
    unloaded(0);
    r.aux("reload", a);
    check("and keeps its position",
          loadOption.find("\"start\":301000") != std::string::npos);
  }
  {
    Rig r;
    int64_t a =
        live(r, [](CreateMessage& m) { m.set_retry_network_errors(true); });
    auto fail = [&] {
      ev[a].clear();
      emit(0, error("300"));
      std::string l;
      for (auto& x : ev[a])
        if (x.find("networkError") == 0) l = x;
      unloaded(0);
      r.aux("reload", a);
      emit(0, src(EMPTY, YES));
      emit(0, LOADED);
      return l;
    };
    emit(0, at(900000));
    emit(0, at(904000));
    check(
        "retry: played is counted from the first time of the load, not from 0",
        fail() == "networkError played=4000");
    check("no start position", noStart());
    check("nothing played", fail() == "networkError played=0");
    emit(0, at(910000));
    check("one time is nothing played", fail() == "networkError played=0");
    emit(0, at(920000));
    emit(0, at(921000));
    emit(0, "{\"seekDone\":{\"mediaId\":\"_a\"}}");
    emit(0, at(990000));
    emit(0, at(993000));
    check("not the part a seek skipped", fail() == "networkError played=3000");
  }
  // Error 61440: up to 3 loads again, after 0, 2 and 4 s, then the error. A
  // load that played for 10 s starts the count over.
  for (int kind : {0, 1, 2})
    for (bool retry : {false, true}) {
      const bool isLive = kind == 0, plays = kind == 2;
      std::string w = std::string(isLive  ? " (live"
                                  : plays ? " (video"
                                          : " (while loading") +
                      (retry ? ", with retry)" : ")");
      Rig r;
      auto f = [&](CreateMessage& m) { m.set_retry_network_errors(retry); };
      int64_t a = isLive ? live(r, f) : r.create(f);
      auto fail = [&] {
        ndl.clear();
        emit(0, error("61440"));
        emit(0, error("61440"));
        unloaded(0);
        idle();
      };
      auto up = [&] {
        if (isLive || plays) {
          emit(0, src(isLive ? EMPTY : FULL, YES));
          emit(0, LOADED);
        }
      };
      if (plays) up();
      fail();
      check("61440, 1st: loads again at once" + w,
            count("unload") == 1 && count("load http") == 1);
      up();
      fail();
      check("2nd: waits" + w, count("unload") == 1 && !count("load http"));
      spin(1700);
      check("still" + w, !count("load http"));
      spin(500);
      check("2 s" + w, count("load http") == 1);
      up();
      fail();
      spin(3700);
      check("3rd: waits longer" + w, !count("load http"));
      spin(500);
      check("4 s" + w, count("load http") == 1 && !has(a, "rror 61440"));
      up();
      fail();
      check("4th: one error with its code and text, no load" + w,
            times(a, "ERROR 61440 net") == 1 && times(a, "onError") == 1 &&
                !has(a, "networkError") && count("load http") == 0 &&
                count("unload") == 1);
    }
  {
    Rig r;
    int64_t a = live(r);
    auto fail = [&](int from, int to) {
      emit(0, at(from));
      emit(0, at(to));
      ndl.clear();
      emit(0, error("61440"));
      unloaded(0);
      idle();
      bool now = count("load http") == 1;
      if (!now) spin(2200);
      emit(0, src(EMPTY, YES));
      emit(0, LOADED);
      return now;
    };
    check("61440 after good playback starts the count over",
          fail(0, 1000) && !fail(5000, 14999) && fail(5000, 15000) &&
              fail(900000, 910000) && !has(a, "ERROR"));
    emit(0, at(0));
    emit(0, at(20000));
    r.aux("unload", a);
    unloaded(0);
    r.aux("reload", a);
    ndl.clear();
    emit(0, error("61440"));
    unloaded(0);
    idle();
    check("also when it was before a hide", count("load http") == 1);
  }
  for (auto how : {"unload", "dispose"}) {
    Rig r;
    int64_t a = live(r);
    emit(0, error("61440"));
    unloaded(0);
    idle();
    emit(0, error("61440"));
    unloaded(0);
    ndl.clear();
    if (*how == 'u')
      r.aux("unload", a);
    else
      send("dispose", TextureMessage(a));
    idle();
    check(std::string("during the wait: nothing to wait for, ") + how,
          replied(how) == 1);
    spin(2300);
    check("no load after it", !count("load http"));
    if (*how == 'u') {
      r.aux("reload", a);
      check("a new reload loads at once", count("load http") == 1);
      spin(100);
      check("once", count("load http") == 1);
    }
  }
  // Dart may send a position near its 100 years for "live" once the stream has
  // a duration: never past the end.
  {
    const int64_t HUGE_POS = 3153599990000;
    auto limited = [&] {
      return !count("seek 3") && count("seek 600000") == 1;
    };
    {
      Rig r;
      int64_t a = live(r);
      emit(0, at(300000));
      emit(0, src(FULL, YES));
      ndl.clear();
      seek(r, a, HUGE_POS);
      check("a seek past the end goes to the end",
            limited() && pos(r, a) == 600000);
      r.aux("unload", a);
      unloaded(0);
      r.aux("reload", a);
      check("and the next load does not start past it",
            loadOption.find("\"start\":600000") != std::string::npos);
    }
    {
      Rig r;
      int64_t a = live(r);
      emit(0, at(300000));
      emit(0, src(FULL, YES));
      r.aux("unload", a);
      seek(r, a, HUGE_POS);
      check("hidden: the same", pos(r, a) == 600000);
      unloaded(0);
      r.aux("reload", a);
      check("hidden: the next load too",
            loadOption.find("\"start\":600000") != std::string::npos);
    }
    {
      Rig r;
      int64_t a = live(r);
      emit(0, "{\"endOfStream\":{\"mediaId\":\"_a\"}}");
      r.aux("unload", a);
      unloaded(0);
      r.aux("reload", a);
      emit(0, src(FULL, YES));
      ndl.clear();
      seek(r, a, HUGE_POS);
      check("while loading, duration known: kept as the end",
            pos(r, a) == 600000);
      emit(0, LOADED);
      check("and sent as it", limited());
    }
    {
      Rig r;
      int64_t a = live(r);
      emit(0, src(FULL, YES));
      r.aux("unload", a);
      unloaded(0);
      r.aux("reload", a);
      emit(0, error("61440"));
      unloaded(0);
      idle();
      ndl.clear();
      seek(r, a, HUGE_POS);
      check("while loading again after 61440: kept as the end",
            pos(r, a) == 600000);
      r.aux("unload", a);
      unloaded(0);
      r.aux("reload", a);
      check("also by the next load",
            loadOption.find("\"start\":600000") != std::string::npos);
    }
    {
      Rig r;
      int64_t a = live(r);
      emit(0, src(FULL, YES));
      r.aux("unload", a);
      unloaded(0);
      r.aux("reload", a);
      seek(r, a, 500000);
      ndl.clear();
      emit(0, src(R"({"duration":400000,"numVideoTracks":1})", YES));
      check("a load that tells a shorter duration: limited to that",
            pos(r, a) == 400000 &&
                ev[a].back() ==
                    "streamInfo live=0 seekable=1 trickable=0 duration=400000");
      emit(0, LOADED);
      check("and sent as that",
            count("seek 400000") == 1 && count("seek") == 1);
    }
    {
      Rig r;
      int64_t a = r.create();
      emit(0, src(FULL));
      emit(0, LOADED);
      ndl.clear();
      seek(r, a, 599000);
      check("a seek before the end is not changed", count("seek 599000") == 1);
    }
  }
  // No sourceInfo: 5 s.
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    spin(4700);
    check("no sourceInfo: waits 5 s", !has(a, "ERROR"));
    spin(500);
    check("then one clear error", times(a, "ERROR -4 ") == 1 &&
                                      has(a, "sourceInfo") &&
                                      has(a, "bufferingEnd"));
  }
  {
    Rig r;
    int64_t a = r.create(), b = r.create(), c = r.create(), d = r.create();
    for (int i = 0; i < 4; i++) emit(i, LOADED);
    emit(0, src(FULL));
    r.aux("unload", b);
    unloaded(1);
    send("dispose", TextureMessage(c));
    unloaded(2);
    emit(3, GONE);
    unloaded(3);
    r.aux("reload", b);
    emit(1, src(FULL));
    emit(1, LOADED);
    spin(5300);
    check("not if it comes, nor for a pipeline that is gone",
          !has(a, "ERROR") && !has(b, "ERROR") && !has(c, "ERROR") &&
              !has(d, "ERROR"));
  }
  // Play after the end.
  {
    Rig r;
    int64_t a = live(r);
    emit(0, at(300000));
    emit(0, "{\"endOfStream\":{\"mediaId\":\"_a\"}}");
    spin(20);
    ndl.clear();
    r.p->Play(TextureMessage(a));
    idle();
    check("play after the end of a live stream: loads again",
          count("unload") == 1 && !count("play") &&
              times(a, "bufferingStart") == 2);
    r.p->Play(TextureMessage(a));
    unloaded(0);
    idle();
    check("once, without a position", count("load http") == 1 && noStart());
    emit(0, src(FULL, YES));
    emit(0, LOADED);
    spin(80);
    check("plays, now with a duration",
          count("play") == 1 && has(a, "streamInfo live=0") &&
              times(a, "bufferingStart") == times(a, "bufferingEnd"));
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, src(FULL));
    emit(0, LOADED);
    emit(0, at(599990));
    emit(0, "{\"endOfStream\":{\"mediaId\":\"_a\"}}");
    spin(50);
    ndl.clear();
    r.p->Play(TextureMessage(a));
    check("a video only plays", count("play") == 1 && !count("unload"));
  }
  for (auto f : {"hls", "dash", ""}) {
    Rig r;
    int64_t a = r.create([&](CreateMessage& m) {
      m.set_low_delay_mode(true);
      m.set_format_hint(f);
    });
    check(std::string("low delay is in the load option, with format ") + f,
          loadOption.find("\"lowDelayMode\":true") != std::string::npos &&
              loadOption.find(*f == 'd' ? "\"MPEG-DASH\"" : "\"HLS\"") !=
                  std::string::npos);
    r.aux("unload", a);
    unloaded(0);
    r.aux("reload", a);
    check("also after a reload",
          loadOption.find("\"lowDelayMode\":true") != std::string::npos);
  }
  {
    Rig r;
    r.create();
    check("and not by default",
          loadOption.find("lowDelayMode") == std::string::npos);
  }
  return finish();
}
