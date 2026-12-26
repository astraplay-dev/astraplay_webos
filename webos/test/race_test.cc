// Random work on the main loop against a platform thread that sends events at
// random times. Checks, for every reply that lets Dart destroy a window: the
// pipelines of that player were unloaded, and confirmed or 3 s old. Every
// request gets exactly one reply.
#include <random>

#include "fake_ndl.h"
struct Pipe {
  std::string id;
  int64_t player;
  int slot;
  gint64 unloadAt = 0;
  bool confirmed = false;
  bool over() const {
    return confirmed ||
           (unloadAt && g_get_monotonic_time() - unloadAt >= 2990000);
  }
};
struct Job {
  gint64 at;
  int slot;
  std::string json;
  int confirm = -1;
};
static std::mutex m;
static std::vector<Pipe> pipes;
static std::vector<Job> jobs;
static std::mt19937 rng;
static int early = 0, loadEarly = 0, dropped = 0, sent = 0, late = 0;
static std::atomic<bool> stop{false};
static bool noDrops = false, hostile = false;
static std::set<int> earlyPipes;
static int rnd(int n) { return rng() % n; }
static void platform() {
  while (!stop) {
    Job j;
    bool got = false;
    {
      std::lock_guard<std::mutex> l(m);
      gint64 now = g_get_monotonic_time();
      size_t f = 0;
      for (size_t i = 1; i < jobs.size(); i++)
        if (jobs[i].at < jobs[f].at) f = i;
      if (!jobs.empty() && jobs[f].at <= now) {
        j = jobs[f];
        jobs.erase(jobs.begin() + f);
        got = true;
      }
      if (got && j.confirm >= 0) {
        pipes[j.confirm].confirmed = true;
        unloadSeen(j.slot);
      }
      if (got) sent++;
    }
    if (got)
      deliver(j.slot, j.json);
    else
      g_usleep(100);
  }
}
static void onLoad(const std::string& u) {
  std::lock_guard<std::mutex> l(m);
  int s = cur;
  for (size_t i = 0; i < pipes.size(); i++)
    if (pipes[i].slot == s && !pipes[i].over()) {
      loadEarly++;
      earlyPipes.insert(i);
    }
  Pipe p{"_" + S(pipes.size()), std::stoll(u.substr(9)), s};
  gint64 now = g_get_monotonic_time();
  auto add = [&](int ms, std::string n, std::string b) {
    jobs.push_back({now + ms * 1000, s,
                    "{\"" + n + "\":{\"mediaId\":\"" + p.id + "\"" + b + "}}"});
  };
  pipes.push_back(p);
  if (rnd(hostile ? 2 : 20) == 0)
    return;  // sends nothing before it is unloaded
  add(rnd(10), "sourceInfo",
      R"(,"seekable":true,"programInfo":[{"duration":)" +
          std::string(rnd(3) ? "60000" : "0") +
          R"(,"numVideoTracks":1,"numAudioTracks":1}])");
  add(rnd(12), "videoInfo", ",\"width\":" + S(1 + rnd(9)) + ",\"height\":9");
  add(10 + rnd(10), "loadCompleted", "");
  for (int i = 0; i < 20; i++)
    add(20 + rnd(100), "currentTime", ",\"currentTime\":" + S(i * 200));
  int e = rnd(12);
  if (e < 3)
    add(rnd(60), "error",
        std::string(",\"errorCode\":") +
            (e == 0   ? "600"
             : e == 1 ? "202"
                      : "61440") +
            ",\"errorText\":\"x\"");
  if (e == 4) add(40, "endOfStream", "");
}
static void onUnl(int s) {
  std::lock_guard<std::mutex> l(m);
  for (int i = pipes.size() - 1; i >= 0; i--)
    if (pipes[i].slot == s) {
      if (pipes[i].unloadAt) return;
      gint64 now = pipes[i].unloadAt = g_get_monotonic_time();
      if (!noDrops && rnd(hostile ? 8 : 25) == 0) {
        dropped++;
        if (rnd(2)) {
          late++;
          if (hostile)
            jobs.push_back(
                {now + (3040 + rnd(300)) * 1000, s,
                 event(rnd(2) ? "loadCompleted" : "playing", pipes[i].id)});
          jobs.push_back({now + (3050 + rnd(600)) * 1000, s,
                          event("unloadCompleted", pipes[i].id)});
        }
        return;
      }
      if (hostile && rnd(4) == 0)
        jobs.push_back(
            {now + rnd(90) * 1000, s, event("loadCompleted", pipes[i].id)});
      if (rnd(hostile ? 3 : 8) == 0) {
        late++;
        jobs.push_back({now + (30 + rnd(60)) * 1000, s,
                        event("unloadCompleted", pipes[i].id)});
      }
      jobs.push_back(
          {now + rnd(30) * 1000, s, event("unloadCompleted", pipes[i].id), i});
      return;
    }
}
int main(int c, char** v) {
  setenv("FLUTTER_APP_ID", "com.webos.x", 1);
  setenv("FLUTTER_BUNDLE_PATH", ".", 1);
  unsigned seed = c > 1 ? atoi(v[1]) : 1;
  int rounds = c > 2 ? atoi(v[2]) : 8;
  hostile = c > 3 && std::string(v[3]) == "hostile";
  keepSlots = true;
  rng.seed(seed);
  std::cout << "seed " << seed << std::endl;
  onLoadUrl = onLoad;
  onUnload = onUnl;
  std::thread t(platform);
  int asked = 0, wrong = 0;
  size_t forwarded = 0, afterEnd = 0;
  for (int round = 0; round < rounds; round++) {
    noDrops = round % 2;
    Rig r;
    // Lines go to Dart too, up to the end of the plugin.
    verbose(round % 4 < 2);
    auto counts = std::make_shared<std::vector<int>>();
    std::vector<int64_t> live;
    auto ask = [&](int64_t id, bool dispose) {
      size_t n = counts->size();
      counts->push_back(0);
      asked++;
      auto done = [counts, n, id] {
        (*counts)[n]++;
        std::lock_guard<std::mutex> l(m);
        for (size_t i = 0; i < pipes.size(); i++)
          if (pipes[i].player == id && !pipes[i].over()) {
            early++;
            earlyPipes.insert(i);
          }
      };
      if (dispose)
        flutter::g_messages.at("dispose")(
            EncodableValue(EncodableList{EncodableValue(
                flutter::CustomEncodableValue(TextureMessage(id)))}),
            [done](const EncodableValue&) { done(); });
      else {
        flutter::MethodCall<EncodableValue> q{
            "unload", std::make_unique<EncodableValue>(EncodableMap{
                          {EncodableValue("textureId"), EncodableValue(id)}})};
        auto res = std::make_unique<flutter::MethodResult<EncodableValue>>();
        res->done = [done](const std::string&) { done(); };
        flutter::MethodChannel<EncodableValue>::Last()(q, std::move(res));
      }
    };
    gint64 end = g_get_monotonic_time() + 1500000;
    while (g_get_monotonic_time() < end) {
      int op = rnd(100);
      int64_t id = live.empty() ? 0 : live[rnd(live.size())];
      if (op < 12) {
        static int64_t next = 1;
        int64_t n = next;
        int64_t got =
            r.create([&](CreateMessage& q) { q.set_uri("http://a/" + S(n)); });
        if (got != n) wrong++;
        next = got + 1;
        live.push_back(got);
        if (rnd(2)) r.p->Play(TextureMessage(got));
      } else if (id && op < 20) {
        ask(id, true);
        if (rnd(3)) live.erase(std::find(live.begin(), live.end(), id));
      } else if (id && op < 28)
        ask(id, false);
      else if (id && op < 38)
        r.aux("reload", id);
      else if (id && op < 45)
        r.p->Play(TextureMessage(id));
      else if (id && op < 50)
        r.p->SeekTo(PositionMessage(id, rnd(9000)), [](auto) {});
      else if (id && op < 55)
        r.p->Position(TextureMessage(id));
      for (int i = rnd(4); i > 0; i--) g_main_context_iteration(nullptr, false);
      if (!flutter::g_logged.empty()) {
        forwarded += flutter::g_logged.size();
        const auto logged = std::move(flutter::g_logged);
        flutter::g_logged.clear();
        for (auto& l : logged) l.reply->ok(nullptr);
      }
      g_usleep(rnd(4000));
    }
    r.p.reset();
    const size_t before = flutter::g_logged.size();
    idle();
    afterEnd += flutter::g_logged.size() - before;
    {
      std::lock_guard<std::mutex> l(m);
      for (auto& p : pipes)
        if (!p.over()) early++;
    }
    for (int n : *counts)
      if (n != 1) wrong++;
  }
  stop = true;
  t.join();
  std::cout << pipes.size() << " pipelines, " << sent << " events, " << dropped
            << " lost confirmations, " << late << " late or repeated, " << asked
            << " requests, " << g_timeouts << " waits of 3 s, "
            << earlyPipes.size() << " pipelines released early\n";
  ndl.clear();
  ev.clear();
  check("no reply while a pipeline can still use its window: " + S(early),
        early == 0);
  check("every request replied exactly once: " + S(wrong), wrong == 0);
  check("no load on a slot whose unload is not over: " + S(loadEarly),
        loadEarly == 0);
  check("log lines reach Dart: " + S(forwarded), forwarded > 0);
  check("and none after the plugin: " + S(afterEnd), afterEnd == 0);
  return finish();
}
