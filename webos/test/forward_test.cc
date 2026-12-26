// With verbose logging on, Dart gets the lines of the native log too, on the
// plugin's own channel: the same text, bounded, and none after the plugin.
#include "fake_ndl.h"
#include "log.h"
using Lines = std::vector<std::string>;
static size_t batches() { return flutter::g_logged.size(); }
static Lines linesOf(const flutter::Asked& a) {
  Lines out;
  for (auto& v : std::get<EncodableList>(*a.arguments))
    out.push_back(std::get<std::string>(v));
  return out;
}
// Answers as Dart does, and returns all lines.
static Lines take() {
  Lines out;
  idle();
  for (size_t i = 0; i < batches(); i++) {
    for (auto& l : linesOf(flutter::g_logged[i])) out.push_back(l);
    const auto reply = flutter::g_logged[i].reply;
    reply->ok(nullptr);
    idle();
  }
  flutter::g_logged.clear();
  return out;
}
static std::string joined(const Lines& lines) {
  std::string out;
  for (auto& l : lines) out += l + "\n";
  return out;
}
static bool in(const std::string& text, const std::string& s) {
  return text.find(s) != std::string::npos;
}
static void clear() {
  take();
  std::lock_guard<std::mutex> l(pm_m);
  pm_text.clear();
  pm_shown.clear();
}
// What the system log shows without its debug level.
static std::string shown() {
  std::lock_guard<std::mutex> l(pm_m);
  return pm_shown;
}
static void waitFor(std::function<bool()> done, int ms = 6000) {
  for (int i = 0; i < ms / 10 && !done(); i++) spin(10);
}
int main() {
  pm_record = true;
  setenv("FLUTTER_APP_ID", "app", 1);
  {
    Rig r;
    r.create();
    emit(0, LOADED);
    idle();
    check("off: nothing is sent", batches() == 0 && !shown().empty());
  }
  std::string all;  // of every part below that has the lines of doc/logging.md
  auto same = [&](const std::string& what) {
    const std::string got = joined(take());
    const bool ok = !got.empty() && got == shown();
    check("Dart gets what the system log shows: " + what, ok);
    if (!ok) std::cout << "--- got\n" << got << "--- shown\n" << shown();
    all += got;
  };
  {  // The app's payload, a DRM video, error texts, 701.
    Rig r;
    clear();
    verbose(true);
    int64_t a = r.create([](CreateMessage& m) {
      m.set_uri("https://u:SECRET1@media.example/SECRET2/a?t=SECRET3");
      m.set_http_headers(EncodableMap{
          {EncodableValue("payload"),
           EncodableValue("{\"option\":{\"customData\":\"SECRET4\"}}")}});
      m.set_drm_configs(EncodableMap{
          {EncodableValue("drmType"), EncodableValue(2)},
          {EncodableValue("useLicenseCallback"), EncodableValue(true)},
          {EncodableValue("licenseServerUrl"),
           EncodableValue("https://licence.example/wv?auth=SECRET5")}});
    });
    emit(0, SRC);
    emit(0, LOADED);
    emit(
        0,
        R"({"drmEncrypted":{"systemId":"sys","key":"SECRET6","drmData":"U0VDUkVUNw==","requestId":1,"mediaId":"_a"}})");
    const std::string licence = "SECRET8";
    EncodableValue v(std::vector<uint8_t>(licence.begin(), licence.end()));
    flutter::g_asked.back().reply->ok(&v);
    emit(0, "SECRET9 not json");
    r.p->SetPlaybackSpeed(PlaybackSpeedMessage(a, 1.5));
    emit(0, error("701"));
    emit(
        0,
        R"({"error":{"errorCode":202,"errorText":"no https:\/\/h.x\/a b?SECRET0","mediaId":"_a"}})");
    unloaded(0);
    same("payload, DRM, 701, a fatal error");
  }
  {  // A quick unload, an old id, error 600, and the loads after 61440.
    Rig r;
    clear();
    int64_t a = r.create();
    emit(0, SRC);
    emit(0, LOADED);
    r.aux("unload", a);
    unloaded(0);
    unloaded(0);
    r.aux("reload", a);
    emit(0, SRC);
    emit(0, LOADED);
    emit(0, error("61440"));
    unloaded(0);
    emit(0, SRC);
    emit(0, LOADED);
    emit(0, GONE);
    same("unload, reload, 61440, 600");
  }
  {  // A slow unload, then one whose event may be of the other pipeline.
    Rig r;
    clear();
    int64_t a = r.create();
    r.aux("unload", a);
    waitFor([] { return replied("unload") == 1; });
    r.aux("reload", a);
    emit(0, event("loadCompleted", idOf(0, 1)));
    r.aux("unload", a);
    emit(0, event("unloadCompleted", idOf(0, 1)));
    unloaded(0);
    same("no unloadCompleted, or one of another pipeline");
  }
  {  // No id, no sourceInfo, and an error that Dart retries.
    Rig r;
    clear();
    r.create([](CreateMessage& m) { m.set_retry_network_errors(true); });
    emit(0, R"({"loadCompleted":{}})");
    emit(0, error("300"));
    unloaded(0);
    same("no mediaId, no sourceInfo, a network error");
  }
  // The native lines that say what the TV's player does (doc/logging.md).
  for (auto s :
       {"Create(w,", "event[0]: {\"sourceInfo\"", "event[0]: {\"loadCompleted\"",
        "event[0]: {\"unloadCompleted\"", "event[0]: drmEncrypted, ",
        "event[0]: not JSON, ", "url: https://media.example/...",
        "payload: from the app, ", "] unloadCompleted, ",
        " ms after NDL_MediaUnload() returned", "no unloadCompleted in time",
        "unloadCompleted of an old mediaId", "not surely of this pipeline",
        "no mediaId seen", "loadCompleted without a sourceInfo",
        "onError(600,", "onError(701,", "onError(61440,", "): left to Dart",
        "OnStateChanged(", "Unload(", "Reload("})
    check(std::string("line of the log: ") + s, in(all, s));
  for (int i = 0; i <= 9; i++)
    check("Dart does not get SECRET" + S(i), !in(all, "SECRET" + S(i)));
  check("nor the challenge", !in(all, "U0VDUkVU"));
  {
    Rig r;
    r.create();
    clear();
    // A part of a character, a line that is too long, and a zero.
    LogInfo("t") << "a\xC3 b\xFF";
    LogInfo("t") << std::string(100000, 'x');
    LogDebug("t") << "hidden";
    Lines got = take();
    bool valid = true;
    size_t longest = 0;
    for (auto& l : got) {
      valid &= g_utf8_validate(l.data(), l.size(), nullptr) != 0;
      longest = std::max(longest, l.size());
    }
    check("Dart can read every line", got.size() == 2 && valid);
    check("a line has a limit", longest > 1000 && longest < 5000);
    check("debug lines stay in the system log", !in(joined(got), "hidden"));

    // A flood while Dart does not answer.
    for (int i = 0; i < 20; i++) LogInfo("t") << "early " << i;
    idle();
    check("one batch goes, and the next waits for the answer", batches() == 1);
    for (int i = 0; i < 100000; i++) {
      LogInfo("t") << "flood " << i;
      if (i % 1000 == 0) idle();
    }
    idle();
    check("still one", batches() == 1);
    size_t largest = 0, before = 0;
    std::string flood;
    int dropped = 0, marks = 0, kept = 0;
    got = take();
    for (auto& l : got) {
      if (in(l, "flood ")) kept++;
      if (in(l, " lines dropped")) {
        marks++;
        dropped += std::stoi(l.substr(l.find_first_of("0123456789")));
      }
    }
    check("a flood is bounded, and what is missing is counted: " + S(kept) +
              " kept, " + S(dropped) + " dropped",
          kept > 100 && kept <= 500 && marks == 1 && kept + dropped == 100000 &&
              in(got.back(), " lines dropped"));
    LogInfo("t") << "after";
    check("then lines come again", joined(take()) == "t after\n");
    for (int i = 0; i < 400; i++) LogInfo("t") << i;
    idle();
    while (batches() && linesOf(flutter::g_logged.back()).size() > 0) {
      largest = std::max(largest, linesOf(flutter::g_logged.back()).size());
      const size_t n = batches();
      flutter::g_logged.back().reply->ok(nullptr);
      idle();
      if (batches() == n) break;
    }
    check("in small batches: " + S(largest), largest <= 50 && batches() == 8);
    flutter::g_logged.clear();

    // Every kind of answer lets the next batch go.
    LogInfo("t") << 1;
    idle();
    LogInfo("t") << 2;
    flutter::g_logged.back().reply->bad("x", "y", nullptr);
    idle();
    LogInfo("t") << 3;
    flutter::g_logged.back().reply->missing();
    idle();
    check("also after a failed answer", batches() == 3);
    take();

    // A hot restart: the old Dart never answers, the new one asks again.
    LogInfo("t") << "to the old one";
    idle();
    const auto old = flutter::g_logged.back().reply;
    flutter::g_logged.clear();
    LogInfo("t") << "waits";
    idle();
    check("nothing without an answer", batches() == 0);
    verbose(true);
    idle();
    check("turned on again, it goes on",
          batches() == 1 && linesOf(flutter::g_logged[0])[0] == "t waits");
    LogInfo("t") << "next";
    old->ok(nullptr);
    idle();
    check("a late answer to the old one does not count", batches() == 1);
    check("the new one's does", joined(take()) == "t waits\nt next\n");

    LogInfo("t") << "queued";
    verbose(false);
    LogInfo("t") << "off";
    idle();
    check("turned off, nothing more is sent, also what was queued",
          batches() == 0);
    verbose(true);
    idle();
    check("nor later", batches() == 0);
  }
  // The plugin goes while lines are queued, one batch is not answered, and
  // LG's threads go on.
  pm_record = false;
  size_t sent = 0;
  int late = 0;
  for (int round = 0; round < 60; round++) {
    std::atomic<bool> stop{false};
    std::vector<std::thread> threads;
    for (int t = 0; t < 2; t++)
      threads.emplace_back([&, t] {
        for (int i = 0; !stop; i++) {
          if (t == 0)
            LogInfo("t") << "thread " << i;
          else
            logEvent("t", 1, "{\"currentTime\":{\"currentTime\":1}}");
          if (i % 50 == 0) g_usleep(200);
        }
      });
    {
      Rig r;
      verbose(true);
      r.create();
      deliver(0, LOADED);
      for (int i = 0; i < 20; i++) {
        g_main_context_iteration(nullptr, false);
        if (round % 2 && batches()) {
          const auto reply = flutter::g_logged.back().reply;
          reply->ok(nullptr);
        }
        g_usleep(100);
      }
      r.p->Initialize();
      for (int k = 0; k < 2; k++) unloaded(0);
      const size_t alive = batches();
      r.p.reset();
      if (batches() != alive) late++;
    }
    const size_t before = batches();
    sent += before;
    spin(2);
    if (before) {
      const auto reply = flutter::g_logged.back().reply;
      reply->ok(nullptr);  // The answer comes when the plugin is gone.
    }
    spin(2);
    if (batches() != before) late++;
    stop = true;
    for (auto& t : threads) t.join();
    flutter::g_logged.clear();
  }
  check("lines of other threads are sent: " + S(sent) + " batches", sent > 60);
  check("nothing is sent once the plugin goes: " + S(late), late == 0);
  {
    Rig r;
    take();
    LogInfo("t") << "again";
    check("a new plugin sends again", in(joined(take()), "t again\n"));
    {
      Rig second;
      flutter::g_logged.clear();
    }
    idle();
    check("and no line goes to one that is gone", batches() == 0);
  }
  verbose(false);
  return finish();
}
