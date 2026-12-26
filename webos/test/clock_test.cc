// Whose "unloadCompleted" is it? The cases that take 30 seconds, and random
// ones, on a clock that the test moves.
//
//   clock [SEQUENCES] [SEED]
#include <random>

#include "fake_clock.h"

// One player on slot 0.
struct One : Rig {
  int64_t id;
  One() { make(); }
  void make() {
    id = create();
    // Else a load without a sourceInfo ends in an error after 5 s.
    p->players_[id]->is_initialized_ = true;
  }
  // The plugin's destructor waits for a running unload, on a clock that stands
  // still by then.
  ~One() {
    send("dispose", TextureMessage(id));
    advance(4000);
  }
  void close() {
    aux("unload", id);
    idle();
  }
  void open() {
    aux("reload", id);
    idle();
  }
  int closed() const { return replied("unload"); }
};

static std::string idAt(int number) { return "_a" + S(number); }
static void sendOf(int number, const char* name) {
  emit(0, event(name, idAt(number)));
}

// A pipeline nobody heard of is forgotten after 30 s, but not while the next
// one has an id that may be its own.
static void lateIdOfASilentOne(bool long_open) {
  const std::string w = long_open ? " (open for 60 s)" : " (closed at 28 s)";
  One r;
  const int p1 = gen[0];
  r.close();
  advance(3000);
  check("a silent pipeline takes 3 s" + w, r.closed() == 1);
  r.open();
  const int p2 = gen[0];
  advance(1000);
  sendOf(p1, "playing");
  advance(long_open ? 59000 : 27000);
  r.close();
  advance(3000);
  check("the next one, silent too" + w, r.closed() == 2);
  r.open();
  const int p3 = gen[0];
  r.close();
  advance(500);
  sendOf(p2, "unloadCompleted");
  check("its late event does not confirm the third" + w, r.closed() == 2);
  sendOf(p3, "unloadCompleted");
  check("the third's own does" + w, r.closed() == 3);
}

// The count does end when the current pipeline shows its id again later.
static void idSeenAgain() {
  One r;
  r.close();
  advance(3000);
  r.open();
  sendOf(gen[0], "loadCompleted");
  advance(31000);
  sendOf(gen[0], "playing");
  r.close();
  sendOf(gen[0], "unloadCompleted");
  check("30 s after a silent one, with an id seen since: at once",
        r.closed() == 2);
}

// Every silent pipeline starts the 30 s again; after them all is quick.
static void silentAgain() {
  One r;
  r.close();
  advance(3000);
  r.open();
  sendOf(gen[0] - 1, "playing");
  advance(26000);
  r.close();
  advance(3000);
  check("a second silent one within the 30 s: 3 s", r.closed() == 2);
  advance(4000);
  r.open();
  r.close();
  sendOf(gen[0] - 1, "unloadCompleted");
  check("its own 30 s count: its late event does not confirm the next",
        r.closed() == 2);
  sendOf(gen[0], "unloadCompleted");
  check("but the next one's own does", r.closed() == 3);
  r.open();
  r.close();
  advance(33000);
  r.open();
  r.close();
  sendOf(gen[0], "unloadCompleted");
  check("30 s after a silent one: at once", r.closed() == 5);
}

static void taken(bool event_first, bool refused) {
  const std::string w =
      std::string(event_first ? " (event first" : " (error first") +
      (refused ? ", unload refused)" : ")");
  One r;
  sendOf(gen[0], "loadCompleted");
  sendOf(gen[0], "playing");
  advance(5000);
  if (refused) refuse = {"unload"};
  const int p = gen[0];
  if (event_first) sendOf(p, "unloadCompleted");
  emit(0, error("600"));
  if (!event_first) sendOf(p, "unloadCompleted");
  refuse.clear();
  r.close();
  advance(3000);
  check("taken by the system: over in 3 s at most" + w, r.closed() == 1);
  int slow = 0;
  for (int i = 0; i < 20; i++) {
    r.open();
    sendOf(gen[0], "loadCompleted");
    advance(5000);
    r.close();
    sendOf(gen[0], "unloadCompleted");
    if (r.closed() != i + 2) {
      slow++;
      advance(3000);
    }
  }
  check("and no later close is slow" + w, slow == 0);
}

// What one random platform does with its pipelines, one after the other.
//
// "0 early" holds only inside this model:
//  - an event comes late by at most 29.9 s after NDL_MediaUnload() (or, for a
//    pipeline that the system took, after that);
//  - a sequence has 14 closes and drops its late events at its end, so none is
//    of a pipeline older than the 16 ids that a slot remembers;
//  - every pipeline has a new id and every event carries it. Ids used again and
//    events without one are only in the direct cases of ids_test.cc.
struct Platform {
  static const int kLate = 29900;  // ms, the latest an event can be

  struct Pipeline {
    gint64 closed_at = 0;         // when NDL_MediaUnload() was called
    gint64 ends_at = G_MAXINT64;  // when it lets go of the window
    bool silent = false;
    bool taken = false;
  };
  struct Message {
    gint64 at;
    int number;
    std::string name;
    bool only_open;  // not when the pipeline is closed by then
  };
  std::mt19937 random;
  bool normal;
  std::map<int, Pipeline> all;
  std::vector<Message> messages;
  int early = 0, closes = 0, slow = 0;

  Platform(unsigned seed, bool normal) : random(seed), normal(normal) {}

  int upTo(int n) { return std::uniform_int_distribution<int>(0, n)(random); }
  bool chance(int percent) { return upTo(99) < percent; }
  void post(int ms, const char* name, bool only_open = false) {
    messages.push_back({g_now + gint64{ms} * 1000, gen[0], name, only_open});
  }

  // The window of the last pipeline is used again, or destroyed. Before the
  // platform has let go of it that is wrong, unless 3 s have passed.
  void windowFree(int number) {
    const auto it = all.find(number);
    if (it == all.end()) return;
    const Pipeline& p = it->second;
    if (g_now < p.ends_at && g_now < p.closed_at + 2999000) early++;
  }

  void loaded() {  // gen[0] is the new one
    windowFree(gen[0] - 1);
    Pipeline& p = all[gen[0]];
    p.silent = chance(normal ? 25 : 45);
    if (p.silent) return;
    for (const char* name : {"sourceInfo", "loadCompleted", "playing"}) {
      if (normal || chance(70)) {
        post(normal || chance(80) ? upTo(300) : upTo(25000), name, normal);
      }
    }
  }

  void unloadCalled(bool refused) {
    Pipeline& p = all[gen[0]];
    p.closed_at = g_now;
    if (p.taken) return;
    if (refused) {  // and it is not known to be gone
      p.ends_at = g_now + 2000000;
      return;
    }
    const int ends =
        normal || chance(50) ? 5 + upTo(395) : upTo(chance(80) ? 2900 : 10000);
    p.ends_at = g_now + gint64{ends} * 1000;
    if (normal || chance(90)) {
      post(ends + (normal || chance(60)
                       ? 0
                       : upTo(chance(50) ? 5000 : kLate - ends)),
           "unloadCompleted");
    }
    if (!normal && chance(15)) {
      post(ends + upTo(kLate - ends), "unloadCompleted");
    }
    if (!normal && chance(30)) post(ends + upTo(kLate - ends), "playing");
  }

  // The system takes the current one: its error 600, and its event before or
  // after that, or never.
  void take() {
    Pipeline& p = all[gen[0]];
    if (p.closed_at || p.taken) return;
    p.taken = true;
    p.ends_at = g_now;
    if (normal || chance(50)) refuse = {"unload"};
    const bool lost = !normal && chance(20);
    const bool first = chance(50);
    if (first && !lost) deliver(0, event("unloadCompleted", idAt(gen[0])));
    if (chance(50)) idle();
    deliver(0, error("600"));
    if (!first && !lost) post(upTo(normal ? 50 : kLate), "unloadCompleted");
    if (!normal && chance(20)) post(upTo(kLate), "unloadCompleted");
    idle();
    refuse.clear();
  }

  // Moves the clock and delivers what is due on the way.
  void run(int ms, const std::function<bool()>& done = nullptr) {
    const gint64 end = g_now + gint64{ms} * 1000;
    while (!done || !done()) {
      auto next = std::min_element(
          messages.begin(), messages.end(),
          [](const Message& a, const Message& b) { return a.at < b.at; });
      gint64 stop = end;
      if (next != messages.end()) stop = std::min(stop, next->at);
      if (const auto due = g_due.upper_bound(g_now); due != g_due.end()) {
        stop = std::min(stop, *due);
      }
      g_now = std::max(g_now, stop);
      if (next != messages.end() && next->at <= g_now) {
        const Message m = *next;
        messages.erase(next);
        if (!m.only_open || (gen[0] == m.number && !all[m.number].closed_at)) {
          deliver(0, event(m.name, idAt(m.number)));
        }
      }
      idle();
      if (g_now >= end) break;
    }
  }
};

static void sequence(Platform& tv) {
  tv.all.clear();
  tv.messages.clear();
  onLoadUrl = [&](const std::string&) { tv.loaded(); };
  onUnload = [&](int) { tv.unloadCalled(refuse.count("unload") > 0); };
  {
    One r;
    for (int i = 0; i < 14; i++) {
      static const int kOpen[] = {0,    0,     50,    300,   1000,
                                  5000, 20000, 28000, 29500, 60000};
      const int open = kOpen[tv.upTo(9)];
      if (tv.chance(12)) {
        tv.run(tv.upTo(open));
        tv.take();
        if (tv.chance(50)) tv.run(tv.upTo(2000));
      } else {
        tv.run(open);
      }
      const bool refused = !tv.normal && tv.chance(3);
      if (refused) refuse = {"unload"};
      const int number = gen[0];
      const gint64 start = g_now;
      const bool replace = tv.chance(15);
      const std::string reply = replace ? "dispose" : "unload";
      const int before = replied(reply);
      if (replace) {
        send("dispose", TextureMessage(r.id));
      } else {
        r.aux("unload", r.id);
      }
      refuse.clear();
      tv.run(4000, [&] { return replied(reply) > before; });
      tv.closes++;
      if (replied(reply) == before) {
        check("every close is answered", false);
        break;
      }
      tv.windowFree(number);
      if (g_now - start >= 2999000) tv.slow++;
      if (tv.chance(30)) tv.run(tv.upTo(3000));
      if (replace) {
        advance(1);  // destroys the old player
        r.make();
      } else {
        r.open();
      }
    }
    onLoadUrl = nullptr;
    onUnload = nullptr;
  }
  ndl.clear();
}

int main(int argc, char** argv) {
  setenv("FLUTTER_APP_ID", "app", 1);
  const int sequences = argc > 1 ? atoi(argv[1]) : 5000;
  const unsigned seed = argc > 2 ? atoi(argv[2]) : 1;

  lateIdOfASilentOne(false);
  lateIdOfASilentOne(true);
  idSeenAgain();
  silentAgain();
  for (bool event_first : {true, false}) {
    for (bool refused : {true, false}) taken(event_first, refused);
  }

  for (bool normal : {true, false}) {
    Platform tv(seed, normal);
    int bad_sequences = 0;
    for (int i = 0; i < sequences; i++) {
      const int before = tv.early;
      sequence(tv);
      bad_sequences += tv.early > before;
    }
    std::cout << (normal ? "normal TV: " : "hostile TV: ") << sequences
              << " sequences, " << tv.closes << " closes, " << tv.slow
              << " took 3 s, " << tv.early << " early in " << bad_sequences
              << " sequences\n";
    check(normal ? "normal TV: no window released early"
                 : "late, repeated and lost events: no window released early",
          tv.early == 0);
    if (normal) check("and every close is confirmed at once", tv.slow == 0);
  }
  return finish();
}
