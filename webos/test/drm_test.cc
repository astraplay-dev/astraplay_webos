// The licence callback: which player is asked, and what a failure does.
#include "fake_ndl.h"

static const std::string CHALLENGE =
    R"({"drmEncrypted":{"systemId":"sys","service":"svc","key":"k","sessionId":"s1","drmData":"Q0hBTA==","requestId":1,"mediaId":"_a"}})";

static void withCallback(CreateMessage& m) {
  m.set_drm_configs(EncodableMap{
      {EncodableValue("drmType"), EncodableValue(2)},
      {EncodableValue("useLicenseCallback"), EncodableValue(true)}});
}

static void withServer(CreateMessage& m) {
  m.set_drm_configs(EncodableMap{
      {EncodableValue("drmType"), EncodableValue(2)},
      {EncodableValue("licenseServerUrl"), EncodableValue("https://l.x/")},
      {EncodableValue("useLicenseCallback"), EncodableValue(false)}});
}

using Reply = std::shared_ptr<flutter::MethodResultFunctions<EncodableValue>>;

struct Drm : Rig {
  int64_t id;
  Drm() {
    flutter::g_asked.clear();
    id = create(withCallback);
    emit(0, SRC);
  }
  Reply challenge(int slot = 0) {
    emit(slot, CHALLENGE);
    return flutter::g_asked.empty() ? nullptr : flutter::g_asked.back().reply;
  }
  bool failed(const std::string& text) {
    return times(id, "ERROR -5 ") == 1 && has(id, text) &&
           times(id, "onError") == 1 && count("0:unload") == 1;
  }
};

static int64_t askedFor() {
  const auto& m = std::get<EncodableMap>(*flutter::g_asked.back().arguments);
  const auto it = m.find(EncodableValue("textureId"));
  return it == m.end() ? -1 : it->second.LongValue();
}

static void answer(const Reply& reply, const std::string& licence = "LIC") {
  EncodableValue v(std::vector<uint8_t>(licence.begin(), licence.end()));
  reply->ok(&v);
  idle();
}

int main() {
  setenv("FLUTTER_APP_ID", "app", 1);
  {
    Drm r;
    const int64_t b = r.create(withCallback);
    const Reply first = r.challenge(0);
    check("the challenge names its player", askedFor() == r.id);
    const Reply second = r.challenge(1);
    check("and the other one its own", askedFor() == b);
    answer(second);
    answer(first);
    check("each answer goes to the slot of its player",
          ndl.end()[-2] == "1:drm TElD" && ndl.back() == "0:drm TElD");
    check("no error", !has(r.id, "ERROR") && !has(b, "ERROR"));
  }
  {
    Drm r;
    r.challenge()->bad("error", "HttpException: 403", nullptr);
    idle();
    check("the callback throws: a player error with its text",
          r.failed("HttpException: 403"));
  }
  {
    Drm r;
    r.challenge()->ok(nullptr);
    idle();
    check("the callback returns null", r.failed("no licence"));
  }
  {
    Drm r;
    EncodableValue v("text");
    r.challenge()->ok(&v);
    idle();
    check("or something else than bytes", r.failed("no licence"));
  }
  {
    Drm r;
    answer(r.challenge(), "");
    check("or no bytes", r.failed("no licence"));
  }
  {
    Drm r;
    const Reply reply = r.challenge();
    if (reply->missing) reply->missing();
    idle();
    check("nobody answers the call", r.failed("licence"));
  }
  {
    Drm r;
    refuse = {"drm"};
    answer(r.challenge());
    refuse.clear();
    check("the platform refuses the licence", r.failed("refused the licence"));
  }

  // Replies that come too late.
  for (bool good : {true, false}) {
    const auto late = [good](const Reply& reply) {
      ndl.clear();
      if (good) {
        answer(reply);
      } else {
        reply->bad("error", "late", nullptr);
        idle();
      }
    };
    const std::string w = good ? ", a licence" : ", a failure";
    {
      Drm r;
      const Reply reply = r.challenge();
      r.aux("unload", r.id);
      late(reply);
      check("after a hide it does not reach the slot" + w,
            !count("drm") && !has(r.id, "ERROR"));
      unloaded(0);
      r.aux("reload", r.id);
      late(reply);
      check("nor the next load" + w, !count("drm") && !has(r.id, "ERROR"));
    }
    {
      Drm r;
      const Reply reply = r.challenge();
      emit(0, error("61440"));
      unloaded(0);
      idle();
      late(reply);
      check("nor a load again after error 61440" + w,
            !count("drm") && !has(r.id, "ERROR"));
    }
    {
      Drm r;
      const Reply reply = r.challenge();
      send("dispose", TextureMessage(r.id));
      unloaded(0);
      spin(20);
      late(reply);
      check("nor a player that is gone" + w, !count("drm"));
    }
  }
  {
    Drm r;
    flutter::g_asked.clear();
    const int64_t b = r.create(withServer);
    r.challenge(1);
    check("with a licence server the app is not asked, and nothing fails",
          flutter::g_asked.empty() && !has(b, "ERROR"));
  }
  return finish();
}
