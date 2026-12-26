// No licence data and no secret part of a URL reaches the log.
#include "fake_ndl.h"
static bool logged(const std::string& s) {
  std::lock_guard<std::mutex> l(pm_m);
  return pm_text.find(s) != std::string::npos;
}
int main() {
  pm_record = true;
  setenv("FLUTTER_APP_ID", "app", 1);
  {
    Rig r;
    auto drm = [](CreateMessage& m) {
      m.set_uri(
          "https://user:PASS1@media.example:8443/TOKEN1/"
          "a.m3u8?hdnts=TOKEN2#TOKEN3");
      m.set_drm_configs(EncodableMap{
          {EncodableValue("drmType"), EncodableValue(2)},
          {EncodableValue("useLicenseCallback"), EncodableValue(true)},
          {EncodableValue("licenseServerUrl"),
           EncodableValue("https://licence.example/wv?auth=TOKEN4")}});
    };
    int64_t a = r.create(drm);
    emit(0, SRC);
    emit(0, LOADED);
    check("host and port are logged, for the video and the licence",
          logged("https://media.example:8443/...") &&
              logged("https://licence.example/..."));
    emit(
        0,
        R"({"drmEncrypted":{"systemId":"sys","service":"svc","key":"KEY1","sessionId":"sess","drmData":"Q0hBTExFTkdF","requestId":1,"mediaId":"_a"}})");
    check("the challenge is asked", !flutter::g_asked.empty());
    std::string lic = "LICENCE-DATA";
    EncodableValue v(std::vector<uint8_t>(lic.begin(), lic.end()));
    flutter::g_asked.back().reply->ok(&v);
    check("the licence reaches the platform",
          count("drm TElDRU5DRS1EQVRB") == 1);
    check("only its size is logged",
          !logged(lic) && !logged("TElDRU5DRS1EQVRB") && logged("12 bytes"));
    check("nor is the challenge",
          !logged("Q0hBTExFTkdF") && !logged("CHALLENGE") && !logged("KEY1"));
    flutter::g_asked.back().reply->bad(
        "x",
        "ClientException: refused, uri=https://licence.example/wv?auth=TOKEN5",
        nullptr);
    check("a failed request: the reason is logged",
          logged("refused, uri=https://licence.example/..."));
    ndlError = "cannot open https://subs.example/TOKEN6/a.vtt";
    refuse = {"source"};
    SubtitleSourceMessage m(a, "https://subs.example/TOKEN6/a.vtt");
    r.p->SetSubtitleSource(m);
    emit(
        0,
        R"({"error":{"errorCode":202,"errorText":"no media at https:\/\/media.example\/TOKEN7\/x?y","mediaId":"_a"}})");
    check("an error text is logged", logged("no media at https:"));
  }
  {
    Rig r;
    r.create([](CreateMessage& m) {
      m.set_uri("https://media.example/b");
      m.set_http_headers(EncodableMap{
          {EncodableValue("payload"),
           EncodableValue(
               "{\"option\":{\"drm\":{\"customData\":\"TOKEN8\"}}}")}});
    });
    check("the app's own load option is used",
          loadOption.find("TOKEN8") != std::string::npos);
  }
  {
    Rig r;
    r.create([](CreateMessage& m) { m.set_uri("file:///media/x.mp4"); });
    check("a local file keeps its path", logged("file:///media/x.mp4"));
  }
  for (auto s : {"TOKEN1", "TOKEN2", "TOKEN3", "TOKEN4", "TOKEN5", "TOKEN6",
                 "TOKEN7", "TOKEN8", "PASS1"})
    check(std::string("not logged: ") + s, !logged(s));
  // URLs that the text search cannot delimit or does not see: the code holds
  // them, so only their host is logged.
  struct Case {
    const char *url, *shown;
  };
  for (auto c : {Case{"https://h.x/o'brien/SECRET?t=1", "https://h.x/..."},
                 {"https://h.x/a b?token=SECRET", "https://h.x/..."},
                 {"https://us'er:SECRET@h.x/a", "https://h.x/..."},
                 {"cdn.x/a?token=SECRET", "cdn.x/..."},
                 {"//cdn.x:81/SECRET", "//cdn.x:81/..."},
                 {"profile://h/SECRET", "profile://h/..."},
                 {"https://u:SEC RET/x@h.x/a", "(unreadable URL)"},
                 {"https://[::1]:80/SECRET", "https://[::1]:80/..."},
                 {"https://h.x", "https://h.x"},
                 {"file:///media/a b.mp4", "file:///media/a b.mp4"}}) {
    {
      std::lock_guard<std::mutex> l(pm_m);
      pm_text.clear();
    }
    Rig r;
    int64_t a = r.create([&](CreateMessage& m) {
      m.set_uri(c.url);
      m.set_drm_configs(EncodableMap{
          {EncodableValue("drmType"), EncodableValue(2)},
          {EncodableValue("licenseServerUrl"), EncodableValue(c.url)}});
    });
    std::string l = c.shown, u = l.find("//cdn") == 0 ? "file:///..." : l;
    check(std::string("only the host: ") + c.url,
          logged("url: " + u + "\n") && logged("Created(" + S(a) + ", " + u) &&
              logged("Create(w," + S(a) + "," + u) &&
              logged("\"licenseUrl\":\"" + l + "\"") && !logged("SECRET") &&
              !logged("RET"));
  }
  {
    {
      std::lock_guard<std::mutex> l(pm_m);
      pm_text.clear();
    }
    Rig r;
    r.create();
    emit(0, LOADED);
    emit(
        0,
        R"({"error":{"errorCode":202,"errorText":"no https://h.x/o'brien/SECRET1 or profile://h/SECRET2","mediaId":"_a"}})");
    check("an apostrophe or a scheme that ends in file, in an error text",
          logged("no https://h.x/...") && !logged("SECRET"));
    emit(0, "not json SECRET3");
    check("an event that is not JSON: its size only",
          !logged("SECRET3") && logged("event[0]: not JSON, 16 bytes"));
  }
  // The events, which are at debug level unless the app asks for them.
  const auto clear = [] {
    std::lock_guard<std::mutex> l(pm_m);
    pm_text.clear();
    pm_shown.clear();
  };
  const auto shown = [](const std::string& s) {
    std::lock_guard<std::mutex> l(pm_m);
    return pm_shown.find(s) != std::string::npos;
  };
  const std::string event = "event[0]: {\"loadCompleted\"";
  clear();
  {
    Rig r;
    r.create();
    emit(0, LOADED);
    check("events are at debug level", logged(event) && !shown("event["));
  }
  {
    Rig r;
    clear();
    verbose(true);
    check("verbose logging can be turned on before the first player",
          replied("verboseLogging") == 1);
    r.create([](CreateMessage& m) {
      m.set_uri("https://media.example/TOKEN1/a?t=TOKEN2");
      m.set_http_headers(EncodableMap{
          {EncodableValue("payload"),
           EncodableValue("{\"option\":{\"customData\":\"TOKEN3\"}}")}});
      m.set_drm_configs(EncodableMap{
          {EncodableValue("drmType"), EncodableValue(2)},
          {EncodableValue("useLicenseCallback"), EncodableValue(true)},
          {EncodableValue("licenseServerUrl"),
           EncodableValue("https://licence.example/wv?auth=TOKEN4")}});
    });
    emit(0, SRC);
    emit(0, LOADED);
    check("then events are at info level",
          shown(event) && shown("event[0]: {\"sourceInfo\""));
    emit(
        0,
        R"({"drmEncrypted":{"systemId":"sys","key":"TOKEN5","drmData":"TOKEN6","requestId":1,"mediaId":"_a"}})");
    check("a DRM event shows its size only",
          shown("event[0]: drmEncrypted, "));
    const std::string licence = "TOKEN7";
    EncodableValue v(std::vector<uint8_t>(licence.begin(), licence.end()));
    flutter::g_asked.back().reply->ok(&v);
    emit(0, "TOKEN8 not json");
    check("an event that is not JSON too", shown("event[0]: not JSON, 15 "));
    // In JSON a URL ends where its string does, whatever is in it.
    for (std::string url :
         {"https:\\/\\/u:TOKEN9@h.x\\/TOKEN1?t=TOKEN2",
          "https://h.x/a b?t=TOKEN3", "https://h.x/a\\\"b?t=TOKEN4",
          "see https://h.x/a and http://h.x/b c TOKEN5"}) {
      clear();
      emit(0, "{\"range\":{\"url\":\"" + url +
                  "\",\"end\":7,\"mediaId\":\"_a\"}}");
      check("a URL in an event is cut, the rest stays: " + url,
            shown("//h.x/...\",\"end\":7,") && !shown("TOKEN"));
    }
    emit(0,
         R"({"x":{"url":"file:///media/a b.mp4","s":"a: b","mediaId":"_a"}})");
    // As the platform or a CDN may write one. The code decodes the string, so
    // an escape hides nothing. [shows] is what is left.
    struct Odd {
      std::string value, shows;
    };
    for (const Odd& c :
         {Odd{"https://user:TOK/EN1@h.x/a", "https://..."},
          {"https://user:TOK?EN1@h.x/a", "https://..."},
          {"https://user:TOK EN1@h.x/a", "https://..."},
          {"https://user:TOKEN1@h.x", "https://h.x"},
          {"https:\\u002f\\u002fh.x\\u002fa?token=TOKEN1", "https://h.x/..."},
          {"https:\\u002F\\/u:TOKEN1@h.x\\u003ft=TOKEN2", "https://h.x/..."},
          {"\\u0068ttps://h.x/TOKEN1", "https://h.x/..."},
          {"//h.x/p?token=TOKEN1", "//h.x/..."},
          {"\\/\\/h.x\\/TOKEN1", "//h.x/..."},
          {"//u:TOK/EN1@h.x/a", "//..."},
          {"h.x/p?token=TOKEN1", "h.x/p?..."},
          {"p.m3u8\\u003ftoken=TOKEN1", "p.m3u8?..."},
          {"{\\\"u\\\":\\\"https:\\\\/\\\\/h.x\\\\/TOKEN1\\\"}",
           "{\\\"u\\\":\\\"https://h.x/..."},
          {"file:///a b.mp4 not https://h.x/TOKEN1",
           "file:///a b.mp4 not https://h.x/..."}}) {
      clear();
      emit(0, "{\"range\":{\"url\":\"" + c.value +
                  "\",\"end\":7,\"mediaId\":\"_a\"}}");
      check("left of " + c.value,
            shown("{\"url\":\"" + c.shows + "\",\"end\":7,") &&
                !logged("TOK") && !logged("EN1"));
    }
    clear();
    emit(
        0,
        "{\"range\":{\"a\":\"\\u00e9\\ud83d\\ude00 \\\"q\\\" \\n\",\"n\":-1.50e3,"
        "\"mediaId\":\"_a\"}}");
    check("what has no URL stays as the TV wrote it",
          shown("{\"a\":\"\\u00e9\\ud83d\\ude00 \\\"q\\\" \\n\",\"n\":-1.50e3,"));
    clear();
    emit(0, "{\"range\":{\"url\":\"h.x/TOKEN1\",}}");
    check("not strict JSON: its size only",
          shown("event[0]: not JSON, ") && !logged("TOKEN"));
    clear();
    {
      Rig r2;
      r2.create([](CreateMessage& m) { m.set_retry_network_errors(true); });
      emit(
          1,
          R"({"error":{"errorCode":300,"errorText":"no https:\/\/h.x\/a b?t=TOKEN1 or c","mediaId":"_a"}})");
      check("an error text is cut like an event, everywhere",
            logged("onError(300,no https://h.x/... at ") &&
                logged(",no https://h.x/... left to Dart") &&
                !logged("TOK") && !logged("EN1"));
    }
    clear();
    r.create();
    emit(0, LOADED);
    emit(0,
         R"({"x":{"url":"file:///media/a b.mp4","s":"a: b","mediaId":"_a"}})");
    check("a file URL stays", shown("file:///media/a b.mp4\",\"s\":\"a: b\""));
    for (int i = 1; i <= 9; i++)
      check("not logged: TOKEN" + S(i), !logged("TOKEN" + S(i)));

    // PmLog drops all but the start of a message over 1024 bytes.
    clear();
    std::string tracks;
    for (int i = 0; i < 60; i++) {
      tracks += (i ? "," : "") + std::string("{\"language\":\"\u00e9") + S(i) +
                "\"}";
    }
    const std::string body = "{\"info\":[" + tracks + "]}";
    emit(0, body);
    std::string joined;
    size_t longest = 0;
    int parts = 0;
    bool whole = true;
    {
      std::lock_guard<std::mutex> l(pm_m);
      std::istringstream lines(pm_shown);
      for (std::string line; std::getline(lines, line);) {
        const size_t at = line.find("event[0] ");
        if (at == std::string::npos) continue;
        const std::string part = line.substr(line.find(": ", at) + 2);
        whole &= !part.empty() && (part[0] & 0xC0) != 0x80;
        joined += part;
        longest = std::max(longest, line.size());
        parts++;
      }
    }
    check("a long event is logged in parts",
          joined == body && parts == 2 && longest < 1000 && whole &&
              shown("event[0] 1/2: {\"info\""));
    clear();
    verbose(false);
    emit(0, LOADED);
    check("and it can be turned off", logged(event) && !shown("event["));
  }
  if (bad) std::cout << pm_text;
  return finish();
}
