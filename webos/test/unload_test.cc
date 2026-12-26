// Unload, then "unloadCompleted" or 3 s, then the reply that lets Dart destroy
// the window.
#include "fake_ndl.h"
static bool subs(int s) { return subscribed[s]; }
static double secs(std::function<bool()> done, double max = 6) {
  gint64 t = g_get_monotonic_time();
  while (!done() && (g_get_monotonic_time() - t) < max * 1e6) {
    idle();
    g_usleep(500);
  }
  return (g_get_monotonic_time() - t) / 1e6;
}
static bool timedOut(double s) { return s > 2.8 && s < 3.8; }
int main() {
  setenv("FLUTTER_APP_ID", "com.webos.x", 1);
  setenv("FLUTTER_BUNDLE_PATH", ".", 1);
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    send("dispose", TextureMessage(a));
    spin(50);
    check("dispose: unloaded, but no reply before unloadCompleted",
          count("0:unload") == 1 && !replied("dispose"));
    check("the slot stays subscribed until then",
          subs(0) && !count("unsubscribe"));
    unloaded(0);
    check("unloadCompleted: one reply, then the slot is given up",
          replied("dispose") == 1 && !subs(0));
    deliver(0, event("unloadCompleted", "_a"));
    cbs[0]((char*)event("unloadCompleted", "_a").data());
    cbs[0]((char*)event("playing", "_a").data());
    spin(20);
    check("events after the player is gone do nothing",
          replied("dispose") == 1);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    send("dispose", TextureMessage(a));
    send("dispose", TextureMessage(a));
    check("a second dispose waits too", !replied("dispose"));
    unloaded(0);
    check("and both reply", replied("dispose") == 2);
    send("dispose", TextureMessage(a));
    check("a third replies at once", replied("dispose") == 3);
  }
  {
    Rig r;
    int64_t a = r.create(), b = r.create();
    emit(0, event("loadCompleted", "_t"));
    emit(1, LOADED);
    bool da = false, db = false;
    send("dispose", TextureMessage(a), &da);
    send("dispose", TextureMessage(b), &db);
    unloaded(1);
    check("two together: only the confirmed one replies", !da && db);
    double t = secs([&] { return da; });
    check("the other one replies after 3 s", timedOut(t));
    spin(20);
    check("its slot is then free", !subs(0));
  }
  {
    Rig r;
    loadFails = true;
    int64_t a = r.create();
    loadFails = false;
    send("dispose", TextureMessage(a));
    idle();
    check("never loaded: dispose replies at once",
          replied("dispose") == 1 && !count("unload"));
  }
  {
    Rig r;
    int64_t a = r.create([](CreateMessage& m) { m.set_window_id("invalid"); });
    send("dispose", TextureMessage(a));
    idle();
    check("no window: dispose replies at once",
          replied("dispose") == 1 && !count("unload"));
  }
  {
    Rig r;
    int64_t a = r.create();
    send("dispose", TextureMessage(a));
    idle();
    check("still loading: dispose unloads and waits",
          count("unload") == 1 && !replied("dispose"));
    unloaded(0, "_never_seen");
    check("and replies", replied("dispose") == 1);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    r.aux("unload", a);
    idle();
    check("hide: Dart hears that the pipeline is gone, but no reply yet",
          has(a, "onUnloaded") && !replied("unload"));
    unloaded(0);
    check("hide: reply after unloadCompleted, once",
          replied("unload") == 1 && times(a, "onUnloaded") == 1);
    r.aux("unload", a);
    check("hide again: nothing to unload, reply at once",
          replied("unload") == 2 && count("unload") == 1);
    r.aux("reload", a);
    emit(0, LOADED);
    r.aux("unload", a);
    send("dispose", TextureMessage(a));
    idle();
    check("dispose during hide: neither replies early",
          replied("unload") == 2 && !replied("dispose") &&
              count("0:unload") == 2);
    unloaded(0);
    check("then both do", replied("unload") == 3 && replied("dispose") == 1);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    r.aux("unload", a);
    double t = secs([] { return replied("unload") > 0; });
    check("hide without the event: reply after 3 s", timedOut(t));
    unloaded(0);
    check("late event: no second reply", replied("unload") == 1);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, event("loadCompleted", "_r"));
    r.aux("unload", a);
    secs([] { return replied("unload") > 0; });
    r.aux("reload", a);
    emit(0, event("loadCompleted", "_r"));
    r.aux("unload", a);
    unloaded(0, "_r");
    check("ids used twice: after a missed event the next one does not count",
          replied("unload") == 1);
    double t = secs([] { return replied("unload") > 1; });
    check("so that unload takes its 3 s", timedOut(t));
    r.aux("reload", a);
    emit(0, event("loadCompleted", "_r"));
    r.aux("unload", a);
    unloaded(0, "_r");
    check("and so does every one with that id", replied("unload") == 2);
    check("no longer than that",
          timedOut(secs([] { return replied("unload") == 3; })));
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    refuse = {"unload"};
    r.aux("unload", a);
    idle();
    check("a failed NDL_MediaUnload is not trusted: no reply yet",
          !replied("unload"));
    refuse.clear();
    double t = secs([] { return replied("unload") > 0; });
    check("reply after 3 s", timedOut(t));
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    emit(0, GONE);
    unloaded(0);
    r.aux("unload", a);
    check("hide after the system took the pipeline: reply at once",
          replied("unload") == 1);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    refuse = {"unload"};
    emit(0, GONE);
    refuse.clear();
    r.aux("unload", a);
    check("the same when the platform has nothing to unload",
          replied("unload") == 1);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    emit(0, GONE);
    r.aux("unload", a);
    idle();
    check("hide right after the system took it: waits for that unload",
          !replied("unload") && count("unload") == 1);
    unloaded(0);
    check("and replies", replied("unload") == 1);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    emit(0, error("202"));
    check("error: sent, pipeline unloaded",
          has(a, "onError") && count("unload") == 1);
    r.aux("unload", a);
    send("dispose", TextureMessage(a));
    idle();
    check("neither release nor dispose of a failed player replies early",
          !replied("unload") && !replied("dispose"));
    unloaded(0);
    check("then both do", replied("unload") == 1 && replied("dispose") == 1);
    r.aux("unload", a);
    check("a player that is gone: reply at once", replied("unload") == 2);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    send("dispose", TextureMessage(a));
    ndl.clear();
    int64_t b = r.create();
    check("quick close and open: a free slot loads at once",
          count("1:load") == 1);
    unloaded(0);
    emit(1, LOADED);
    check("both go on", replied("dispose") == 1 && has(b, "mediaId"));
  }
  {
    Rig r;
    std::vector<int64_t> id;
    for (int i = 0; i < 5; i++) {
      id.push_back(r.create());
      emit(i, LOADED);
    }
    ndl.clear();
    int64_t six = r.create();
    idle();
    check("6th player: created at once, the oldest is told",
          six == id[0] + 5 && has(id[0], "ERROR -1 num of pipelines") &&
              count("0:unload") == 1);
    check("its load waits for the slot",
          !count("load http") && subs(0) && has(six, "bufferingStart"));
    unloaded(0);
    check("unloadCompleted: it loads in that slot",
          ndl.back().find("0:load http") == 0 && count("0:unsubscribe") == 1 &&
              !has(six, "ERROR"));
    emit(0, LOADED);
    check("and plays on", has(six, "mediaId"));
    check("the others are kept", !has(id[1], "ERROR") && !has(id[4], "ERROR"));
  }
  {
    Rig r;
    std::vector<int64_t> id;
    for (int i = 0; i < 5; i++) {
      id.push_back(r.create());
      emit(i, LOADED);
    }
    int64_t f = r.create(), g = r.create();
    send("dispose", TextureMessage(f));
    idle();
    check("dispose of a player that waits for a slot replies at once",
          replied("dispose") == 1);
    ndl.clear();
    unloaded(1);
    check("the next in line gets the first free slot",
          count("load http") == 1 && !has(g, "ERROR"));
    unloaded(0);
    check("the disposed one never loads", count("load http") == 1);
  }
  {
    Rig r;
    std::vector<int64_t> id;
    for (int i = 0; i < 5; i++) {
      id.push_back(r.create());
      emit(i, LOADED);
    }
    int64_t f = r.create();
    double t = secs([] { return ndl.back().find("0:load http") == 0; });
    check("6th player without the event: loads after 3 s",
          timedOut(t) && !has(f, "ERROR"));
    emit(0, event("loadCompleted", "_new"));
    send("dispose", TextureMessage(f));
    idle();
    unloadSeen(0);
    emit(0, event("unloadCompleted", idOf(0, 1)));
    check("a stale unloadCompleted of the player before does not release it",
          !replied("dispose"));
    emit(0, event("unloadCompleted", "_new"));
    check("its own does", replied("dispose") == 1);
  }
  {
    Rig r;
    std::vector<int64_t> id;
    for (int i = 0; i < 5; i++) {
      id.push_back(r.create());
      emit(i, LOADED);
    }
    int64_t f = r.create();
    loadFails = true;
    unloaded(0);
    loadFails = false;
    check("a waiting load that is refused reports its error",
          has(f, "ERROR -3") && has(f, "bufferingEnd"));
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, SRC);
    emit(0, LOADED);
    r.p->Play(TextureMessage(a));
    emit(0, at(20000));
    ndl.clear();
    emit(0, GONE);
    emit(0, at(25000));
    idle();
    check("the system takes a playing pipeline: no load before unloadCompleted",
          count("unload") == 1 && !count("load http"));
    check("times of the old pipeline are ignored",
          r.p->Position(TextureMessage(a)).value().position() == 20000);
    unloaded(0);
    check("then it loads where it was",
          count("load http") == 1 &&
              loadOption.find("\"start\":20000") != std::string::npos);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, SRC);
    emit(0, LOADED);
    r.p->Play(TextureMessage(a));
    emit(0, GONE);
    emit(0, GONE);
    r.aux("unload", a);
    unloaded(0);
    spin(20);
    check("hide cancels the load that waited",
          count("load http") == 1 && replied("unload") == 1);
  }
  {
    Rig r;
    int64_t a = r.create();
    ndl.clear();
    emit(0, error("61440"));
    check("playing error while loading: unloads, waits",
          count("unload") == 1 && !count("load http"));
    unloaded(0);
    check("and loads again", count("load http") == 1 && !has(a, "ERROR"));
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    r.aux("unload", a);
    ndl.clear();
    emit(0, event("playing", "_a"));
    emit(0, error("202"));
    r.p->Pause(TextureMessage(a));
    check("late events do not revive an unloaded pipeline",
          ndl.empty() && !has(a, "ERROR"));
    unloaded(0);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    emit(0, GONE);
    check("error code as a number", count("unload") == 1);
    unloaded(0);
    r.aux("reload", a);
    emit(0, LOADED);
    emit(0, error("\"202\""));
    check("error code as a string, as the guide types it (p. 49)",
          has(a, "ERROR 202"));
  }
  {
    Rig r;
    for (int i = 0; i < 5; i++) {
      r.create();
      emit(i, LOADED);
    }
    auto& l = flutter::g_listen;
    CreateMessage m{EncodableMap{}};
    m.set_window_id("w");
    m.set_uri("http://a/late.m3u8");
    int64_t six = r.p->Create(m).value().texture_id();
    loadFails = true;
    unloaded(0);
    loadFails = false;
    spin(20);
    std::string n = "flutter.io/videoPlayer/videoEvents" + S(six);
    check("a load that fails before Dart listens keeps the player",
          l.count(n) == 1);
    if (l.count(n)) l[n](std::make_unique<Sink>(six));
    idle();
    check("so that Dart hears of it, once", times(six, "ERROR -3") == 1);
    send("dispose", TextureMessage(six));
    check("and can dispose it", replied("dispose") == 1);
  }
  {
    Rig r;
    auto quiet = [&] {
      CreateMessage m{EncodableMap{}};
      m.set_window_id("w");
      m.set_uri("http://a/x.m3u8");
      return r.p->Create(m).value().texture_id();
    };
    quiet();
    for (int i = 1; i < 5; i++) r.create();
    ndl.clear();
    int64_t b = r.create();
    unloaded(0);
    check("an evicted player without a listener still gives up its slot",
          count("0:load") == 1 && !has(b, "ERROR"));
  }
  for (bool answered : {true, false}) {
    Rig r;
    std::vector<int64_t> id;
    for (int i = 0; i < 3; i++) {
      id.push_back(r.create());
      emit(i, LOADED);
    }
    send("dispose", TextureMessage(id[0]));
    std::thread t([&] {
      g_usleep(150000);
      if (answered)
        for (int i = 0; i < 3; i++) deliver(i, event("unloadCompleted", "_a"));
    });
    gint64 b = g_get_monotonic_time();
    r.p.reset();
    double s = (g_get_monotonic_time() - b) / 1e6;
    check(answered ? "engine shutdown: every pipeline is unloaded and "
                     "confirmed before the plugin is gone"
                   : "engine shutdown without events: gone after 3 s",
          count(":unload") == 3 &&
              (answered ? s > 0.14 && s < 1 : timedOut(s)) &&
              replied("dispose") == 1);
    t.join();
    spin(20);
    std::string last;
    for (auto& x : ndl)
      if (x.find("unsubscribe") != std::string::npos) {
        last = "u";
      } else if (x.find("unload") != std::string::npos && last == "u")
        last = "bad";
    check("no slot is given up before the last unload", last == "u");
    for (int i = 0; i < 5; i++) unloadSeen(i);
  }
  auto old = [](int back, const char* n = "unloadCompleted") {
    emit(0, event(n, idOf(0, back)));
  };
  auto hide = [](Rig& r, int64_t a) {
    r.aux("unload", a);
    idle();
    return replied("unload");
  };
  for (bool known : {true, false}) {
    std::string w = known ? "" : ", own id unknown";
    {
      Rig r;
      int64_t a = r.create();
      emit(0, LOADED);
      hide(r, a);
      unloaded(0);
      r.aux("reload", a);
      if (known) emit(0, LOADED);
      hide(r, a);
      old(1);
      check(
          "a second unloadCompleted of a confirmed pipeline does not confirm "
          "the next" +
              w,
          replied("unload") == 1);
      unloaded(0);
      check("its own does", replied("unload") == 2);
    }
    {
      Rig r;
      int64_t a = r.create();
      emit(0, LOADED);
      refuse = {"unload"};
      emit(0, GONE);
      refuse.clear();
      r.aux("reload", a);
      if (known) emit(0, LOADED);
      hide(r, a);
      old(1);
      check(
          "late unloadCompleted of a pipeline the system took and that refused "
          "the unload" +
              w,
          replied("unload") == 0);
      unloaded(0);
      check("its own does", replied("unload") == 1);
    }
    {
      Rig r;
      int64_t a = r.create();
      for (int i = 1; i < 3; i++) {
        emit(0, LOADED);
        hide(r, a);
        secs([&] { return replied("unload") == i; });
        r.aux("reload", a);
      }
      if (known) emit(0, LOADED);
      hide(r, a);
      old(2);
      check("two timeouts, then the first one's late event" + w,
            replied("unload") == 2);
      old(1);
      check("and the second one's", replied("unload") == 2);
      old(2);
      check("and a duplicate", replied("unload") == 2);
      unloaded(0);
      check("its own does", replied("unload") == 3);
    }
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, LOADED);
    refuse = {"unload"};
    hide(r, a);
    refuse.clear();
    secs([] { return replied("unload") > 0; });
    r.aux("reload", a);
    old(1, "loadCompleted");
    check("late events of a pipeline that refused the unload",
          times(a, "mediaId") == 1);
    hide(r, a);
    old(1);
    check("late event of an unload that failed", replied("unload") == 1);
    unloaded(0);
    check("its own does", replied("unload") == 2);
  }
  {
    Rig r;
    int64_t a = r.create();
    hide(r, a);
    secs([] { return replied("unload") > 0; });
    r.aux("reload", a);
    emit(0, LOADED);
    hide(r, a);
    old(1);
    check("late event of a pipeline whose id was never seen",
          replied("unload") == 1);
    unloaded(0);
    check("its own does", replied("unload") == 2);
  }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, SRC);
    emit(0, LOADED);
    emit(0, at(20000));
    hide(r, a);
    secs([] { return replied("unload") > 0; });
    r.aux("reload", a);
    std::string id = idOf(0, 1);
    auto late = [&] {
      old(1, "loadCompleted");
      old(1, "playing");
      emit(0, "{\"currentTime\":{\"currentTime\":55000,\"mediaId\":\"" + id +
                  "\"}}");
      emit(0,
           "{\"error\":{\"errorCode\":202,\"errorText\":\"x\",\"mediaId\":\"" +
               id + "\"}}");
    };
    late();
    check(
        "late events of a pipeline that timed out do not touch the next one "
        "while it loads",
        times(a, "mediaId") == 1 && !has(a, "ERROR") &&
            r.p->Position(TextureMessage(a)).value().position() == 20000);
    emit(0, LOADED);
    late();
    check("nor once it plays",
          times(a, "mediaId") == 2 && !has(a, "ERROR") &&
              r.p->Position(TextureMessage(a)).value().position() == 20000);
    hide(r, a);
    old(1);
    check("nor its id", replied("unload") == 1);
    unloaded(0);
    check("which its own event confirms", replied("unload") == 2);
  }
  for (auto n : {"playing", "loadCompleted"})
    for (bool known : {true, false}) {
      Rig r;
      std::string w =
          std::string(" (") + n + (known ? ")" : "), own id unknown");
      int64_t a = r.create();
      emit(0, LOADED);
      hide(r, a);
      unloaded(0);
      r.aux("reload", a);
      if (known) emit(0, LOADED);
      old(1, n);
      hide(r, a);
      old(1);
      check(
          "a straggler of a confirmed pipeline does not lend its id to the "
          "next" +
              w,
          replied("unload") == 1 ||
              (!known && n == std::string("loadCompleted")));
      unloaded(0);
      if (known || n == std::string("playing"))
        check("whose own event confirms it" + w, replied("unload") == 2);
    }
  {
    Rig r;
    int64_t a = r.create();
    emit(0, event("loadCompleted", "_same"));
    hide(r, a);
    unloaded(0, "_same");
    r.aux("reload", a);
    emit(0, event("loadCompleted", "_same"));
    emit(0, event("playing", "_same"));
    hide(r, a);
    unloaded(0, "_same");
    check(
        "a platform that uses an id again: plays, but its unload is not "
        "confirmed early",
        replied("unload") == 1 && times(a, "mediaId") == 2);
    check("it takes 3 s",
          timedOut(secs([] { return replied("unload") == 2; })));
  }
  static const std::string
      SAME =
          R"({"sourceInfo":{"seekable":true,"programInfo":[{"duration":600000,"numVideoTracks":1,"numAudioTracks":1}],"mediaId":"_same"}})",
      DRM =
          "{\"drmEncrypted\":{\"systemId\":\"s\",\"drmData\":\"QUJD\","
          "\"mediaId\":\"_same\"}}";
  auto drm = [](CreateMessage& m) {
    m.set_drm_configs(EncodableMap{
        {EncodableValue("drmType"), EncodableValue(2)},
        {EncodableValue("useLicenseCallback"), EncodableValue(true)}});
  };
  for (bool timeout : {true, false}) {
    std::string w = timeout ? " (unload timed out)" : " (unload confirmed)";
    Rig r;
    int64_t a = r.create();
    emit(0, event("loadCompleted", "_same"));
    send("dispose", TextureMessage(a));
    if (!timeout) unloaded(0, "_same");
    secs([] { return replied("dispose") == 1; });
    spin(20);
    int64_t b = r.create(drm);
    r.p->Play(TextureMessage(b));
    size_t before = flutter::g_asked.size();
    emit(0, DRM);
    check("an id used again: a DRM challenge that comes first is answered" + w,
          flutter::g_asked.size() == before + 1);
    emit(0, SAME);
    emit(0, event("loadCompleted", "_same"));
    emit(0, event("playing", "_same"));
    emit(0, "{\"currentTime\":{\"currentTime\":7000,\"mediaId\":\"_same\"}}");
    check("and it plays" + w,
          has(b, "initialized") && has(b, "mediaId") && count("0:play") == 1 &&
              r.p->Position(TextureMessage(b)).value().position() == 7000);
    r.aux("unload", b);
    idle();
    unloaded(0, "_same");
    check("its unload is not confirmed early" + w, !replied("unload"));
    check("it takes 3 s" + w,
          timedOut(secs([] { return replied("unload") == 1; })));
  }
  {
    Rig r;
    int64_t a = r.create(drm);
    emit(0, event("loadCompleted", "_same"));
    hide(r, a);
    secs([] { return replied("unload") > 0; });
    r.aux("reload", a);
    emit(0, LOADED);
    size_t before = flutter::g_asked.size();
    emit(0, DRM);
    check("a late DRM challenge is dropped once the new id is known",
          flutter::g_asked.size() == before);
  }
  {
    Rig r;
    int64_t a = r.create();
    hide(r, a);
    secs([] { return replied("unload") > 0; });
    r.aux("reload", a);
    old(1, "playing");
    hide(r, a);
    old(1);
    check(
        "a late event of a pipeline without a known id does not lend its id to "
        "the next",
        replied("unload") == 1);
    unloaded(0);
    check("whose own event confirms it", replied("unload") == 2);
  }
  check("no load came before the unload of its slot was over",
        early_loads == 0);
  return finish();
}
