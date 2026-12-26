// A fake NDL plus helpers that drive the real plugin, player and pigeon
// handlers.
#pragma once
#include <flutter/event_channel.h>
#include <flutter_webos.h>
#include <glib.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

#include "messages.h"
#define private public  // for resetSlots() and playerOf() only
#include "video_player_plugin.h"
#include "webos_player.h"
#undef private
#include <NDL/NDL_media.h>
#include <PmLogLib.h>

#include <pbnjson.hpp>

#include <algorithm>
#include <atomic>
#include <functional>
#include <iostream>
#include <mutex>
#include <set>
#include <thread>
using flutter::EncodableList;
using flutter::EncodableMap;
using flutter::EncodableValue;
static std::vector<std::string> ndl;
static std::map<int64_t, std::vector<std::string>> ev;
static std::vector<std::string> replies;
static int cur = -1;
static std::mutex cb_m;
static void (*cbs[8])(char*);
static bool loadFails = false;
static std::set<std::string> refuse;
static std::string loadOption;
static const char* ndlError = "ndl says no";
static bool subscribed[8];
static int bad = 0;
// Every load gets its own mediaId: "_a" in an event stands for the slot's
// current one, "_a<N>". idOf(slot,1) is the load before it.
static std::atomic<int> gen[8];
static std::string idOf(int s, int back = 0) {
  return "_a" + std::to_string(gen[s] - back);
}
static std::string own(int s, std::string j) {
  for (size_t i; (i = j.find("\"_a\"")) != std::string::npos;)
    j.replace(i, 4, "\"" + idOf(s) + "\"");
  return j;
}
// JSON as the TV reads it, and no key twice: which one counts is not defined.
static bool validOption(const std::string& text) {
  pbnjson::Reader reader(text);
  const pbnjson::NodeRef node = reader.document();
  return reader.ok && node->type == 'o' && !reader.duplicate_key;
}
static std::string S(long long x) { return std::to_string(x); }
static int call(const std::string& n, const std::string& a = "") {
  ndl.push_back(S(cur) + ":" + n + (a.empty() ? "" : " " + a));
  cur = -1;
  return refuse.count(n) ? -1 : 0;
}
// When NDL_MediaUnload() was called on a slot whose event has not come. A load
// before it, or before 3 s, breaks the guide's p. 30.
static std::mutex out_m;
static gint64 outstanding[8];
static int early_loads = 0;
static void unloadSeen(int s) {
  std::lock_guard<std::mutex> l(out_m);
  outstanding[s] = 0;
}
static bool isOutstanding(int s) {
  std::lock_guard<std::mutex> l(out_m);
  return outstanding[s] && g_get_monotonic_time() - outstanding[s] < 2990000;
}
static std::function<void(int)> onUnload;  // lets a test answer by itself
static std::function<void(const std::string&)> onLoadUrl;
extern "C" {
int NDL_MediaSetPlayer(int s) {
  cur = s;
  return 0;
}
int NDL_MediaInitWithWindowId(int, const char*) { return 0; }
int NDL_MediaSubscribeEvents(void (*c)(char*)) {
  std::lock_guard<std::mutex> l(cb_m);
  cbs[cur] = c;
  subscribed[cur] = true;
  return 0;
}
int NDL_MediaUnsubscribeEvents() {
  std::lock_guard<std::mutex> l(cb_m);
  subscribed[cur] = false;
  return call("unsubscribe");
}
int NDL_MediaLoadWithOption(const char* u, const char* o) {
  loadOption = o;
  if (!validOption(loadOption)) {
    bad++;
    std::cout << "FAIL load option: " << loadOption << std::endl;
  }
  gen[cur]++;
  if (isOutstanding(cur)) early_loads++;
  if (onLoadUrl) onLoadUrl(u);
  call("load", u);
  return loadFails ? -1 : 0;
}
int NDL_MediaUnload() {
  int s = cur;
  int r = call("unload");
  {
    std::lock_guard<std::mutex> l(out_m);
    outstanding[s] = r ? 0 : g_get_monotonic_time();
  }
  if (onUnload) onUnload(s);
  return r;
}
int NDL_MediaPlay() { return call("play"); }
int NDL_MediaPause() { return call("pause"); }
int NDL_MediaSeekTo(long long p) { return call("seek", S(p)); }
int NDL_MediaSetPlaybackRate(double r) {
  std::ostringstream text;
  text << r;
  return call("rate", text.str());
}
int NDL_MediaSelectTrack(const char* t, int i) {
  return call("select", std::string(t) + S(i));
}
int NDL_MediaSetSubtitleEnable(bool b) { return call("enable", S(b)); }
int NDL_MediaSetSubtitleSync(int t) { return call("sync", S(t)); }
const char* NDL_MediaGetError() { return ndlError; }
int NDL_MediaSetDrmOperation(const char*, const char* d, const char*,
                             const char*, const char*, const char*, int) {
  return call("drm", d);
}
int NDL_MediaSetSubtitleColor(const char* c) { return call("color", c); }
int NDL_MediaSetSubtitleFontSize(int s) { return call("size", S(s)); }
int NDL_MediaSetSubtitlePosition(int p) { return call("position", S(p)); }
int NDL_MediaSetSubtitleEncoding(const char* e) { return call("encoding", e); }
int NDL_MediaSetSubtitleSource(const char* u, const char* e) {
  return call("source", std::string(u) + " [" + e + "]");
}
}
struct Sink : flutter::EventSink<> {
  int64_t id;
  Sink(int64_t i) : id(i) {}
  void Success(const EncodableValue& v) override {
    auto& m = std::get<EncodableMap>(v);
    std::string s = std::get<std::string>(m.at(EncodableValue("event")));
    for (auto k : {"width", "position", "played"}) {
      auto i = m.find(EncodableValue(k));
      if (i != m.end())
        s += std::string(" ") + k + "=" + S(i->second.LongValue());
    }
    if (m.count(EncodableValue("sizeFromTracks"))) s += " fromTracks";
    for (auto k : {"live", "seekable", "trickable", "isPlaying"}) {
      auto i = m.find(EncodableValue(k));
      if (i != m.end())
        s += std::string(" ") + k + "=" + S(std::get<bool>(i->second));
    }
    for (auto k : {"refused", "speed"}) {
      auto i = m.find(EncodableValue(k));
      if (i != m.end()) {
        std::ostringstream text;
        text << std::get<double>(i->second);
        s += std::string(" ") + k + "=" + text.str();
      }
    }
    {
      auto i = m.find(EncodableValue("duration"));
      if (i != m.end()) s += " duration=" + S(i->second.LongValue());
    }
    ev[id].push_back(s);
  }
  void Error(const std::string&, const std::string& m,
             const EncodableValue&) override {
    ev[id].push_back("ERROR " + m);
  }
};
static void idle() { while (g_main_context_iteration(nullptr, false)); }
static void spin(int ms) {
  gint64 e = g_get_monotonic_time() + ms * 1000;
  while (g_get_monotonic_time() < e) {
    idle();
    g_usleep(500);
  }
}
// Delivers on the calling thread; false when nobody is subscribed.
static bool deliver(int slot, std::string j) {
  void (*c)(char*);
  {
    std::lock_guard<std::mutex> l(cb_m);
    c = subscribed[slot] ? cbs[slot] : nullptr;
  }
  if (!c) return false;
  j = own(slot, j);
  c(j.data());
  return true;
}
static void emit(int slot, std::string j) {
  j = own(slot, j);
  if (!deliver(slot, j) && cbs[slot]) cbs[slot](j.data());
  idle();
}
static std::string event(const std::string& n, const std::string& id) {
  return "{\"" + n + "\":{\"mediaId\":\"" + id + "\"}}";
}
static void unloaded(int slot, const std::string& id = "_a") {
  unloadSeen(slot);
  emit(slot, event("unloadCompleted", id));
}
static void check(const std::string& n, bool ok) {
  std::cout << (ok ? "ok   " : "FAIL ") << n << std::endl;
  if (!ok) {
    bad++;
    for (auto& x : ndl) std::cout << "     ndl " << x << "\n";
    for (auto& p : ev)
      for (auto& x : p.second)
        std::cout << "     ev" << p.first << " " << x << "\n";
    for (auto& x : replies) std::cout << "     reply " << x << "\n";
  }
}
static int count(const std::string& s) {
  int n = 0;
  for (auto& x : ndl) n += x.find(s) != std::string::npos;
  return n;
}
static bool has(int64_t id, const std::string& s) {
  for (auto& x : ev[id])
    if (x.find(s) != std::string::npos) return true;
  return false;
}
static int times(int64_t id, const std::string& s) {
  int n = 0;
  for (auto& x : ev[id]) n += x.find(s) != std::string::npos;
  return n;
}
static int replied(const std::string& s) {
  int n = 0;
  for (auto& x : replies) n += x == s;
  return n;
}
// Sends a pigeon message; returns "" on success, "code: message" on error.
template <class M>
static std::string send(const std::string& method, const M& m,
                        bool* flag = nullptr) {
  auto e = std::make_shared<std::string>("no reply");
  flutter::g_messages.at(method)(
      EncodableValue(
          EncodableList{EncodableValue(flutter::CustomEncodableValue(m))}),
      [e, flag, method](const EncodableValue& r) {
        replies.push_back(method);
        if (flag) {
          *flag = true;
          return;
        }
        auto& l = std::get<EncodableList>(r);
        *e = l.size() < 2 ? ""
                          : std::get<std::string>(l[0]) + ": " +
                                std::get<std::string>(l[1]);
      });
  return *e;
}
// What the plugin remembers of each slot belongs to one rig. Not for race_test:
// its late events cross rigs.
static bool keepSlots = false;
template <class T>
static auto resetUnknown(int) -> decltype(T::s_slot_unknown_[0] = 0, void()) {
  for (int i = 0; i < T::kMaxSlots; i++) T::s_slot_unknown_[i] = 0;
}
template <class T>
static void resetUnknown(long) {}
static void resetSlots() {
  for (auto& o : WebOSPlayer::s_slot_old_) o.clear();
  resetUnknown<WebOSPlayer>(0);
}
struct Rig {
  flutter::PluginRegistrar r;
  std::unique_ptr<VideoPlayerPlugin> p;
  int64_t last = 0;
  Rig() {
    ndl.clear();
    ev.clear();
    replies.clear();
    refuse.clear();
    loadFails = false;
    if (!keepSlots) resetSlots();
    p.reset(new VideoPlayerPlugin(&r, nullptr));
    life("resumed");
  }
  // Leaves every slot free and nothing outstanding for the next rig.
  ~Rig() {
    if (p) {
      p->Initialize();
      for (int k = 0; k < 2; k++)
        for (int i = 0; i < 5; i++)
          if (cbs[i]) unloaded(i);
      p.reset();
    }
  }
  void life(const std::string& s) {
    g_view["appLifecycleState"]("AppLifecycleState." + s);
    idle();
  }
  void saver(bool on) {
    g_view["screenSaverStatus"](on ? "{\"screensaver\":true}"
                                   : "{\"screensaver\":false}");
    idle();
  }
  int64_t create(std::function<void(CreateMessage&)> f = nullptr) {
    CreateMessage m{EncodableMap{}};
    m.set_window_id("w");
    m.set_uri("http://a/" + S(last + 1) + ".m3u8");
    if (f) f(m);
    auto o = p->Create(m);
    last = o.value().texture_id();
    auto& l = flutter::g_listen;
    std::string n = "flutter.io/videoPlayer/videoEvents" + S(last);
    if (l.count(n)) l[n](std::make_unique<Sink>(last));
    return last;
  }
  void aux(const std::string& n, int64_t id, const std::string& w = "w9") {
    flutter::MethodCall<EncodableValue> c{
        n, std::make_unique<EncodableValue>(
               EncodableMap{{EncodableValue("textureId"), EncodableValue(id)},
                            {EncodableValue("windowId"), EncodableValue(w)}})};
    auto res = std::make_unique<flutter::MethodResult<EncodableValue>>();
    res->done = [n](const std::string& e) {
      replies.push_back(n + (e.empty() ? "" : "!" + e));
    };
    flutter::MethodChannel<EncodableValue>::Last()(c, std::move(res));
  }
};
// What `WebosVideoPlayer.verboseLogging` sends. Needs no player.
static void verbose(bool on) {
  flutter::MethodCall<EncodableValue> c{
      "verboseLogging", std::make_unique<EncodableValue>(EncodableMap{
                            {EncodableValue("enabled"), EncodableValue(on)}})};
  auto res = std::make_unique<flutter::MethodResult<EncodableValue>>();
  res->done = [](const std::string& e) {
    replies.push_back("verboseLogging" + (e.empty() ? "" : "!" + e));
  };
  flutter::MethodChannel<EncodableValue>::Last()(c, std::move(res));
}
static const std::string LOADED = "{\"loadCompleted\":{\"mediaId\":\"_a\"}}";
static const std::string GONE =
    "{\"error\":{\"errorCode\":600,\"errorText\":\"rm\"}}";
static const std::string SRC =
    R"({"sourceInfo":{"seekable":true,"programInfo":[{"duration":600000,"numVideoTracks":2,"numAudioTracks":1}],"mediaId":"_a"}})";
static std::string src(const std::string& programs,
                       const std::string& flags = "") {
  return "{\"sourceInfo\":{" + flags + "\"programInfo\":[" + programs +
         "],\"mediaId\":\"_a\"}}";
}
static std::string at(int ms) {
  return R"({"currentTime":{"currentTime":)" + S(ms) + ",\"mediaId\":\"_a\"}}";
}
static std::string error(const std::string& code) {
  return "{\"error\":{\"errorCode\":" + code +
         ",\"errorText\":\"net\",\"mediaId\":\"_a\"}}";
}
static int finish() {
  std::cout << (bad ? "FAILED\n" : "all passed\n");
  return bad;
}
