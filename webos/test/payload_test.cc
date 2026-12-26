// The app's own load option (the "payload" header): valid JSON, no key twice,
// the app's fields and the package's. Every load option of every other test is
// checked for the first two as well, see fake_ndl.h.
#include "fake_ndl.h"

using pbnjson::JDomParser;
using pbnjson::JValue;

static bool logged(const std::string& s) {
  std::lock_guard<std::mutex> l(pm_m);
  return pm_text.find(s) != std::string::npos;
}

static JValue sent() { return JDomParser::fromString(loadOption); }
static JValue option() { return sent()["option"]; }
static bool is(const JValue& v, const std::string& text) {
  return v.isString() && v.asString() == text;
}
static bool is(const JValue& v, int64_t number) {
  return v.isNumber() && v.asNumber<int64_t>() == number;
}
static int64_t start() {
  const JValue v = option()["transmission"]["playTime"]["start"];
  return v.isNumber() ? v.asNumber<int64_t>() : -1;
}

struct Payload : Rig {
  int64_t id;
  Payload(const std::string& payload, int64_t start_position = 0,
          std::function<void(CreateMessage&)> f = nullptr) {
    loadOption.clear();
    id = create([&](CreateMessage& m) {
      m.set_window_id("w1");
      m.set_http_headers(
          EncodableMap{{EncodableValue("payload"), EncodableValue(payload)}});
      if (start_position) m.set_start_position(start_position);
      if (f) f(m);
    });
  }
  void reloadAt(int64_t position, const std::string& window = "w2") {
    emit(0, SRC);
    emit(0, LOADED);
    p->Play(TextureMessage(id));
    if (position) emit(0, at(position));
    aux("unload", id);
    unloaded(0);
    loadOption.clear();
    aux("reload", id, window);
  }
};

static void wants(const std::string& name, bool more = true) {
  check(name, validOption(loadOption) && is(option()["appId"], "app") &&
                  is(option()["windowId"], "w1") && more);
}

static void reader() {
  for (const char* good :
       {"{}", " {\"a\":[1,-2.5e3,true,null,\"\\u0041\\\"\"]} ", "[]", "\"x\""})
    check(std::string("JSON: ") + good, JDomParser::fromString(good).isValid());
  for (const char* wrong :
       {"", "{", "{\"a\":1,}", "[1,]", "{\"a\" 1}", "{a:1}", "{} x", "01",
        "\"a", "\"\n\"", "HLS", "{\"a\":}", "\"\\x\""})
    check(std::string("not JSON: ") + wrong,
          !JDomParser::fromString(wrong).isValid());
  check("a key twice is seen", !validOption("{\"o\":{\"a\":1,\"a\":2}}") &&
                                   validOption("{\"o\":{\"a\":1},\"a\":2}"));
}

int main() {
  pm_record = true;
  setenv("FLUTTER_APP_ID", "app", 1);
  reader();

  {
    Payload r(R"({"option":{}})");
    wants("an empty option gets the package's fields");
  }
  {
    Payload r(R"({"option":{"x":1.25,"s":"a\"\\\n"}})");
    wants("a field of the app stays as it is",
          option()["x"].node->text == "1.25" && is(option()["s"], "a\"\\\n"));
  }
  {
    // The nested one comes first in the text.
    Payload r(R"({"a":{"option":{"x":1}},"option":{"y":2}})");
    wants("a nested object called option is left alone",
          sent()["a"]["option"].objectSize() == 1 && is(option()["y"], 2));
  }
  {
    Payload r(R"({"option":{"windowId":"mine","appId":"other"}})");
    check("the package's window wins, an appId of the app stays",
          validOption(loadOption) && is(option()["windowId"], "w1") &&
              is(option()["appId"], "other"));
    r.reloadAt(20000);
    check("a reload names the new window",
          validOption(loadOption) && is(option()["windowId"], "w2") &&
              is(option()["appId"], "other") && start() == 20000);
  }
  for (const char* id : {"7", "null", "{}"}) {
    Payload r(std::string(R"({"option":{"appId":)") + id + "}}");
    wants(std::string("an appId that is no string is replaced: ") + id);
  }
  {
    Payload r(R"({"option":{"transmission":null,"adaptiveStreaming":null}})",
              5000, [](CreateMessage& m) {
                m.set_max_video_width(static_cast<int64_t>(1280));
                m.set_max_video_height(static_cast<int64_t>(720));
              });
    wants("null for transmission and adaptiveStreaming is none",
          start() == 5000 &&
              is(option()["adaptiveStreaming"]["maxWidth"], 1280) &&
              is(option()["adaptiveStreaming"]["maxHeight"], 720));
  }
  {
    Payload r(
        R"({"option":{"transmission":{"y":2,"playTime":{"start":90000,"x":1}},"adaptiveStreaming":{"maxWidth":640}}})",
        5000, [](CreateMessage& m) {
          m.set_max_video_width(static_cast<int64_t>(1280));
          m.set_max_video_height(static_cast<int64_t>(720));
        });
    wants("the app's start and size limit are used",
          start() == 90000 &&
              option()["adaptiveStreaming"].objectSize() == 1 &&
              is(option()["adaptiveStreaming"]["maxWidth"], 640));
    r.reloadAt(120000);
    check("a reload starts at the position and keeps the rest",
          validOption(loadOption) && start() == 120000 &&
              is(option()["transmission"]["playTime"]["x"], 1) &&
              is(option()["transmission"]["y"], 2) &&
              option()["adaptiveStreaming"].objectSize() == 1);
  }
  {
    Payload r(R"({"option":{"transmission":{"playTime":{"start":90000}}}})");
    r.reloadAt(0);
    check("a reload at 0 sends the app's start again", start() == 90000);
  }
  {
    Payload r(R"({"option":{"transmission":{"playTime":7}}})", 5000);
    wants("a playTime that is no object is the app's on the first load",
          is(option()["transmission"]["playTime"], 7));
    r.reloadAt(20000);
    check("and is replaced on a reload", start() == 20000);
  }
  const auto drm = [](CreateMessage& m) {
    m.set_drm_configs(EncodableMap{
        {EncodableValue("drmType"), EncodableValue(2)},
        {EncodableValue("licenseServerUrl"),
         EncodableValue("https://l.x/a")}});
  };
  for (const char* none : {"", R"(,"option":null)", R"(,"option":"x")",
                           R"(,"option":[1])", R"(,"option":7)"}) {
    Payload r(std::string(R"({"mediaTransportType":"UDP","x":{"y":[1,2]})") +
                  none + "}",
              5000, drm);
    wants(std::string("no option to use, the other fields stay") + none,
          is(sent()["mediaTransportType"], "UDP") &&
              sent()["x"]["y"].arraySize() == 2 && start() == 5000 &&
              is(option()["drm"]["licenseUrl"], "https://l.x/a"));
  }
  {
    Payload r(R"({"x":1})", 0, [](CreateMessage& m) {
      m.set_uri("http://a/lowDelayMode-MPEG-DASH.m3u8");
    });
    wants("without a stream type of the app it gets the package's",
          is(sent()["mediaTransportType"], "HLS") && is(sent()["x"], 1) &&
              option()["lowDelayMode"].isNull());
  }
  {
    Payload r(R"({"option":{"x":1}})", 0, drm);
    wants("an option of the app still replaces the package's",
          option()["drm"].isNull() && sent()["mediaTransportType"].isNull());
  }
  for (const char* text :
       {"{\"option\":{\"SECRET\":1,}}", "[\"SECRET HLS\"]", "SECRET-MSIIS"}) {
    {
      std::lock_guard<std::mutex> l(pm_m);
      pm_text.clear();
    }
    Payload r(text, 5000, [&](CreateMessage& m) {
      drm(m);
      m.set_uri("http://a/x");
      m.set_format_hint(std::string("dash"));
      m.set_low_delay_mode(true);
    });
    wants(std::string("not a JSON object: the package's own option, ") + text,
          is(sent()["mediaTransportType"], "MPEG-DASH") && start() == 5000 &&
              option()["drm"].isObject() && option()["lowDelayMode"].asBool());
    check("with a warning that does not show it",
          logged("payload is not a JSON object") && !logged("SECRET"));
  }
  // The real library writes such a text only up to some depth, and says that it
  // has succeeded. The stand-in does the same.
  {
    std::string deep = "{\"SECRET\":" + std::string(150, '[') +
                       std::string(150, ']') + "}";
    Payload r(deep, 5000);
    wants("nested too deep to be written: the package's own option",
          start() == 5000 && loadOption.find("SECRET") == std::string::npos);
    check("with a warning that does not show it",
          logged("cannot be written as JSON") && !logged("SECRET"));
  }
  return finish();
}
