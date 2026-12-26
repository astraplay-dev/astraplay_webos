// One player: positions and seeks over a reload, failed loads, the size limit,
// the size at "initialized", and what "videoInfo" sends.
#include <pbnjson.hpp>

#include "fake_ndl.h"

static const std::string SOURCE =
    R"({"sourceInfo":{"seekable":true,"programInfo":[{"duration":60000,"numVideoTracks":2,"numAudioTracks":1,"videoTrackInfo":[{"width":640,"height":360},{"width":1920,"height":1080,"bitrate":6000000,"frameRate":29.97,"codec":"h264"},{"height":720}]}],"mediaId":"_a"}})";

static std::string videoInfo(const std::string& fields) {
  return R"({"videoInfo":{)" + fields + R"(,"mediaId":"_a"}})";
}

// A player on slot 0 whose unloads are confirmed at once.
struct Player : Rig {
  int64_t id;
  explicit Player(bool loaded = true,
                  std::function<void(CreateMessage&)> f = nullptr) {
    id = create(f);
    if (loaded) {
      emit(0, SOURCE);
      emit(0, LOADED);
      spin(80);
    }
  }
  void play() { p->Play(TextureMessage(id)); }
  void pause() { p->Pause(TextureMessage(id)); }
  void seek(int64_t to) {
    p->SeekTo(PositionMessage(id, to), [](auto) {});
  }
  int64_t position() {
    return p->Position(TextureMessage(id)).value().position();
  }
  void hide() {
    aux("unload", id);
    unloaded(0);
  }
  void clear() {
    ndl.clear();
    ev[id].clear();
  }
};

static bool startsAt(int64_t ms) {
  return loadOption.find("\"start\":" + S(ms)) != std::string::npos;
}

int main() {
  setenv("FLUTTER_APP_ID", "app", 1);
  {
    Player r(false);
    emit(0, SOURCE);
    spin(120);
    check("onLoaded is not sent before loadCompleted",
          has(r.id, "initialized") && !has(r.id, "onLoaded"));
    r.seek(9000);
    check("a seek while first loading waits, the position is the target",
          !count("seek") && r.position() == 9000);
    r.play();
    ndl.clear();
    emit(0, LOADED);
    spin(80);
    check("then play, seek 9000, onLoaded",
          ndl == std::vector<std::string>{"0:play", "0:seek 9000"} &&
              has(r.id, "onLoaded"));
  }
  for (int target : {45000, 5000, 0}) {
    Player r;
    r.play();
    emit(0, at(20000));
    r.hide();
    r.clear();
    r.aux("reload", r.id);
    check("a reload starts at the old position", startsAt(20000));
    r.seek(target);
    check("the position during the reload is the target " + S(target),
          r.position() == target);
    ndl.clear();
    emit(0, SOURCE);
    emit(0, LOADED);
    check("the seek is performed once, after play",
          ndl == std::vector<std::string>{"0:play", "0:seek " + S(target)} &&
              r.position() == target);
  }
  {
    Player r;
    r.play();
    emit(0, at(20000));
    r.pause();
    r.hide();
    r.aux("reload", r.id);
    ndl.clear();
    emit(0, LOADED);
    check("paused stays paused", ndl.empty());
  }
  {
    Player r;
    emit(0, at(20000));
    r.hide();
    r.seek(3000);
    check("a seek while unloaded moves the position", r.position() == 3000);
    r.aux("reload", r.id);
    check("and the start", startsAt(3000));
    r.seek(7000);
    r.hide();
    r.aux("reload", r.id);
    check("a waiting seek survives a hide during the reload", startsAt(7000));
    ndl.clear();
    emit(0, LOADED);
    check("and is not sent twice", !count("seek"));
  }
  {
    Player r;
    emit(0, at(20000));
    r.hide();
    r.clear();
    loadFails = true;
    r.aux("reload", r.id);
    loadFails = false;
    check("a failed reload: bufferingEnd, one error, the call fails",
          ev[r.id] == std::vector<std::string>{"bufferingStart", "bufferingEnd",
                                               "onError",
                                               "ERROR -3 load failed"} &&
              replied("reload!reload_failed") == 1);
  }
  {
    Player r;
    r.hide();
    r.clear();
    r.aux("reload", r.id, "invalid");
    check("a reload without a window: an error, no load",
          replied("reload!reload_failed") == 1 && has(r.id, "ERROR -2") &&
              ndl.empty());
  }
  {
    Rig r;
    loadFails = true;
    const int64_t id = r.create();
    loadFails = false;
    check("a failed first load reaches the listener",
          has(id, "bufferingEnd") && has(id, "ERROR -3"));
  }
  {
    const auto limit = [](CreateMessage& m) {
      m.set_max_video_width(static_cast<int64_t>(1280));
      m.set_max_video_height(static_cast<int64_t>(720));
    };
    const auto sent = [] {
      return loadOption.find(
                 "\"adaptiveStreaming\":{\"maxWidth\":1280,"
                 "\"maxHeight\":720}") != std::string::npos;
    };
    Player r(true, limit);
    check("the size limit is in the load option", sent());
    r.hide();
    r.aux("reload", r.id);
    check("also on a reload", sent());
    Rig other;
    other.create([&](CreateMessage& m) {
      limit(m);
      m.set_http_headers(
          EncodableMap{{EncodableValue("payload"),
                        EncodableValue(R"({"option":{"x":1}})")}});
    });
    check("and in the app's own load option", sent());
  }
  {
    Player r;
    check("no size limit by default",
          loadOption.find("adaptiveStreaming") == std::string::npos);
  }
  {
    Player r;
    r.play();
    emit(0, at(59500));
    emit(0, event("endOfStream", "_a"));
    r.hide();
    r.aux("reload", r.id);
    r.clear();
    spin(1200);
    check("an old end of stream does not reach the reload",
          !has(r.id, "completed"));
  }
  {
    Player r;
    r.clear();
    const std::string size = "\"width\":1280,\"height\":720";
    emit(0, videoInfo(size + ",\"bitrate\":2500000"));
    emit(0, videoInfo(size + ",\"bitrate\":2500000"));
    emit(0, videoInfo(size));
    check("videoInfo is sent on a change only", times(r.id, "videoInfo") == 2);
    check("the size once", times(r.id, "videoSize width=1280") == 1);
  }

  // LG's guide has sourceInfo, loadCompleted, and videoInfo only "before the
  // playing event" (p. 47-48).
  {
    Player r;
    check("no videoInfo yet: the size of the largest track that has one",
          has(r.id, "initialized width=1920 fromTracks"));
    emit(0, videoInfo("\"width\":1920,\"height\":1080"));
    check("the real size is still sent, also if it is the same",
          times(r.id, "videoSize width=1920") == 1);
  }
  {
    Player r(false);
    emit(0, videoInfo("\"width\":1280,\"height\":720"));
    emit(0, SOURCE);
    check("videoInfo came first: its size, not that of a track",
          has(r.id, "initialized width=1280") && !has(r.id, "fromTracks"));
  }
  {
    Player r(false);
    emit(0, SRC);
    check("no size anywhere: 0",
          has(r.id, "initialized width=0") && !has(r.id, "fromTracks"));
  }

  // The app's own load option.
  {
    const auto with = [](std::string option) {
      return [option](CreateMessage& m) {
        m.set_start_position(static_cast<int64_t>(5000));
        m.set_http_headers(
            EncodableMap{{EncodableValue("payload"), EncodableValue(option)}});
      };
    };
    Player r(
        true,
        with(
            R"({"option":{"transmission":{"playTime":{"start":90000,"x":1},"y":2}}})"));
    check("its own start is used by the first load",
          startsAt(90000) && !startsAt(5000));
    emit(0, at(120000));
    r.seek(20000);
    r.hide();
    r.aux("reload", r.id);
    check("a reload keeps the position", startsAt(20000) && !startsAt(90000));
    check("and the rest of the option",
          loadOption.find("\"x\":1") != std::string::npos &&
              loadOption.find("\"y\":2") != std::string::npos);
  }
  {
    const std::string url = "https://l.x/a?q=\"x\\y\"\n";
    Rig r;
    r.create([&](CreateMessage& m) {
      m.set_window_id("w\"1");
      m.set_drm_configs(EncodableMap{
          {EncodableValue("drmType"), EncodableValue(2)},
          {EncodableValue("licenseServerUrl"), EncodableValue(url)}});
    });
    const pbnjson::JValue option =
        pbnjson::JDomParser::fromString(loadOption)["option"];
    check("strings in the load option are escaped",
          option["drm"]["licenseUrl"].asString() == url &&
              option["windowId"].asString() == "w\"1" &&
              loadOption.find('\n') == std::string::npos);
  }

  // The system takes the pipeline (error 600) around a change of the app state.
  for (std::string state : {"inactive", "hidden"}) {
    for (bool playing : {true, false}) {
      Player r;
      if (playing) r.play();
      emit(0, at(20000));
      r.life("inactive");
      r.life(state);
      emit(0, GONE);
      unloaded(0);
      check("taken while leaving (" + state + "): Dart is not told a pause",
            !has(r.id, "isPlaying"));
      r.aux("unload", r.id);
      r.life("paused");
      // The stock controller pauses on this state.
      r.pause();
      r.aux("reload", r.id);
      r.life("inactive");
      r.life("resumed");
      ndl.clear();
      emit(0, SOURCE);
      emit(0, LOADED);
      check(std::string("after the return it is ") +
                (playing ? "playing" : "paused"),
            count("play") == (playing ? 1 : 0) && startsAt(20000));
    }
  }
  {
    Player r;
    r.play();
    r.life("inactive");
    emit(0, GONE);
    unloaded(0);
    r.pause();
    r.life("resumed");
    idle();
    check("a pause after that is kept", count("load http") == 1);
  }
  {
    Player r;
    r.play();
    r.life("inactive");
    emit(0, GONE);
    unloaded(0);
    r.life("resumed");
    idle();
    check("back without having been hidden: loads again",
          count("load http") == 2);
  }
  {
    Player r;
    r.play();
    const int64_t top = r.create();
    emit(1, LOADED);
    r.life("inactive");
    emit(0, GONE);
    unloaded(0);
    r.life("resumed");
    idle();
    check("another player is on top: Dart now hears of the pause",
          has(r.id, "isPlayingStateUpdate isPlaying=0") &&
              count("load http") == 2);
    (void)top;
  }
  return finish();
}
